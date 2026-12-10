// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBridgeTelemetry.h"

#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "AnalyticsEventAttribute.h"
#include "Dom/JsonObject.h"
// EngineAnalytics.h pulls IAnalyticsProviderET.h, which is what GetProvider()
// returns — no separate provider include is needed or wanted here.
#include "EngineAnalytics.h"
#include "Misc/App.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#endif

namespace
{

/**
 * The allowlist IS the database schema.
 *
 * Each entry maps a wire field (lowerCamelCase, as the server emits it) to the
 * analytics attribute name (PascalCase, as the database column is called). An
 * attribute not listed here is DROPPED rather than forwarded, which is what makes
 * "one schema, forever" enforceable: the Unreal Canvas app cannot add a column by
 * sending one, and a new fact has to be a new value of EventType/Action.
 *
 * Adding a row here is therefore a schema change and needs the analytics team,
 * not just a Unreal Canvas PR.
 */
struct FUnrealCanvasTelemetryAttribute
{
	const TCHAR* WireField;
	const TCHAR* AttributeName;
	/** Numeric attributes are sent as numbers so the column is queryable as one. */
	bool bNumeric;
};

const FUnrealCanvasTelemetryAttribute UNREALCANVAS_TELEMETRY_ATTRIBUTES[] = {
	{ TEXT("schemaVersion"),    TEXT("SchemaVersion"),    true  },
	{ TEXT("type"),             TEXT("EventType"),        false },
	{ TEXT("action"),           TEXT("Action"),           false },
	{ TEXT("actor"),            TEXT("Actor"),            false },
	{ TEXT("actorDetail"),      TEXT("ActorDetail"),      false },
	{ TEXT("surface"),          TEXT("Surface"),          false },
	{ TEXT("subject"),          TEXT("Subject"),          false },
	{ TEXT("subjectDetail"),    TEXT("SubjectDetail"),    false },
	{ TEXT("result"),           TEXT("Result"),           false },
	{ TEXT("count"),            TEXT("Count"),            true  },
	{ TEXT("durationMs"),       TEXT("DurationMs"),       true  },
	{ UE::UnrealCanvas::ExternalNames::TelemetrySessionIdField, UE::UnrealCanvas::ExternalNames::TelemetrySessionIdAttribute, false },
	{ TEXT("canvasId"),         TEXT("CanvasId"),         false },
	{ TEXT("runId"),            TEXT("RunId"),            false },
	{ TEXT("serverVersion"),    TEXT("ServerVersion"),    false },
	{ TEXT("extra"),            TEXT("Extra"),            false },
};

/**
 * The one attribute the bridge adds itself instead of reading it from the record: the
 * program Unreal Canvas runs in, the editor or an app built on the editor engine such as
 * Unreal Canvas App. Only this side knows it, and no sender can set it. It is part of the
 * schema like the allowlist, so renaming it is a schema change too.
 */
constexpr const TCHAR* HostAttributeName = TEXT("Host");

/**
 * The programs Host can name. The executable's name tells the editor from an app built on
 * the editor engine, but a project can build its own editor under its own name, which can
 * name a project that is not public yet, so a program not listed here is sent as Other.
 * A new app built on the editor engine adds its name here.
 */
const TCHAR* const ListedHosts[] = {
	TEXT("UnrealEditor"),
	TEXT("UnrealCanvasApp"),
};

constexpr const TCHAR* OtherHost = TEXT("Other");

/** Host for a program, from its executable's name as FApp::GetName() gives it. */
FString ToHostName(const FString& ProgramName)
{
	for (const TCHAR* ListedHost : ListedHosts)
	{
		if (ProgramName.Equals(ListedHost, ESearchCase::IgnoreCase))
		{
			return ListedHost;
		}
	}
	return OtherHost;
}

/** The allowlist's attributes plus Host. */
constexpr int32 NumAttributes = static_cast<int32>(UE_ARRAY_COUNT(UNREALCANVAS_TELEMETRY_ATTRIBUTES)) + 1;

/**
 * Bound on one batch, as a backstop against a runaway emitter on the Unreal Canvas side.
 *
 * The server already rate-limits, so this can only fire if that limiter is
 * bypassed or broken — but the two halves ship from different version-control
 * systems, so the sink does not get to assume the source is well-behaved.
 */
constexpr int32 MaxRecordsPerBatch = 500;

/** Longest string forwarded for any attribute. Mirrors the server's own clamp. */
constexpr int32 MaxAttributeChars = 512;

FString ClampAttribute(const FString& Value)
{
	return Value.Len() > MaxAttributeChars ? Value.Left(MaxAttributeChars) : Value;
}

/** Build the attribute array for one record, allowlist-first. */
TArray<FAnalyticsEventAttribute> BuildAttributes(const TSharedPtr<FJsonObject>& Record)
{
	TArray<FAnalyticsEventAttribute> Attributes;
	Attributes.Reserve(NumAttributes);

	// Iterate the ALLOWLIST, not the record's own fields. Every event therefore
	// carries the same attribute set in the same order even when the sender
	// omitted a field, so the database rows stay uniform and a missing value
	// reads as empty rather than as an absent column.
	for (const FUnrealCanvasTelemetryAttribute& Spec : UNREALCANVAS_TELEMETRY_ATTRIBUTES)
	{
		if (Spec.bNumeric)
		{
			double Number = 0.0;
			Record->TryGetNumberField(Spec.WireField, Number);
			Attributes.Emplace(Spec.AttributeName, static_cast<int64>(Number));
		}
		else
		{
			FString Value;
			Record->TryGetStringField(Spec.WireField, Value);
			Attributes.Emplace(Spec.AttributeName, ClampAttribute(Value));
		}
	}

	static const FString HostName = ToHostName(FApp::GetName());
	Attributes.Emplace(HostAttributeName, HostName);

	return Attributes;
}

} // namespace

const TCHAR* FUnrealCanvasBridgeTelemetry::EventName()
{
	// One name for every Unreal Canvas fact. Motion Design has seven
	// (Editor.Usage.MotionDesign.Scene, .PlaceActor, Editor.Usage.MaterialDesigner,
	// ...) and each needed its own schematization pass; Unreal Canvas spends that once.
	return TEXT("Editor.Usage.UnrealCanvas");
}

int32 FUnrealCanvasBridgeTelemetry::RecordBatch(const TSharedPtr<FJsonObject>& Payload)
{
	if (!Payload.IsValid())
	{
		return 0;
	}

	// Checked FIRST, before any parsing work: when the editor user has opted out
	// of analytics there is no provider and nothing to do, and this is the single
	// point at which Unreal Canvas's telemetry inherits that consent.
	if (!FEngineAnalytics::IsAvailable())
	{
		return 0;
	}

	const TArray<TSharedPtr<FJsonValue>>* Records = nullptr;
	if (!Payload->TryGetArrayField(TEXT("records"), Records) || Records == nullptr)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] telemetry event has no 'records' array.");
		return 0;
	}

	int32 Recorded = 0;
	for (const TSharedPtr<FJsonValue>& Value : *Records)
	{
		if (Recorded >= MaxRecordsPerBatch)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] telemetry batch exceeded %d records; dropping the rest.",
				MaxRecordsPerBatch);
			break;
		}

		const TSharedPtr<FJsonObject>* Record = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Record) || Record == nullptr)
		{
			continue;
		}

		// An event with no type is unusable to every query the schema exists to
		// serve, so it is dropped rather than recorded as an untyped row that
		// would have to be filtered out of each of them.
		FString EventType;
		if (!(*Record)->TryGetStringField(TEXT("type"), EventType) || EventType.IsEmpty())
		{
			continue;
		}

		FEngineAnalytics::GetProvider().RecordEvent(EventName(), BuildAttributes(*Record));
		++Recorded;
	}

	UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasBridge] recorded %d telemetry event(s).", Recorded);
	return Recorded;
}

#if WITH_DEV_AUTOMATION_TESTS

namespace
{

TSharedPtr<FJsonObject> ParseRecord(const FString& Json)
{
	TSharedPtr<FJsonObject> Object;
	FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object);
	return Object;
}

FString AttributeValue(const TArray<FAnalyticsEventAttribute>& Attributes, const TCHAR* Name)
{
	for (const FAnalyticsEventAttribute& Attribute : Attributes)
	{
		if (Attribute.GetName() == Name)
		{
			return Attribute.GetValue();
		}
	}
	return TEXT("<missing>");
}

} // namespace

/**
 * The wire-field -> attribute-name mapping is a cross-VCS contract: the server
 * (git) picks the field names, this allowlist (P4) picks the column names, and a
 * one-sided rename fails SILENTLY — the column simply goes empty for every event.
 * Nothing else in either codebase catches that, which is why it is tested here.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasTelemetryAttributeMappingTest,
	"UnrealCanvas.Bridge.Telemetry.AttributeMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasTelemetryAttributeMappingTest::RunTest(const FString& /*Parameters*/)
{
	const TSharedPtr<FJsonObject> Record = ParseRecord(FString::Printf(TEXT(R"({
		"schemaVersion": 1,
		"type": "Generate",
		"action": "Executed",
		"actor": "EDA",
		"actorDetail": "Unreal Editor",
		"surface": "Graph",
		"subject": "imageGenerator",
		"subjectDetail": "genmedia-imagen-4",
		"result": "Success",
		"count": 4,
		"durationMs": 8321,
		"%s": "sess-1",
		"canvasId": "canvas-1",
		"runId": "run-1",
		"serverVersion": "0.9.0",
		"extra": "{}"
	})"), UE::UnrealCanvas::ExternalNames::TelemetrySessionIdField));
	TestTrue(TEXT("fixture parses"), Record.IsValid());
	if (!Record.IsValid())
	{
		return false;
	}

	const TArray<FAnalyticsEventAttribute> Attributes = BuildAttributes(Record);

	TestEqual(TEXT("every allowlisted attribute and Host is present"),
		Attributes.Num(), NumAttributes);

	TestEqual(TEXT("EventType"), AttributeValue(Attributes, TEXT("EventType")), TEXT("Generate"));
	TestEqual(TEXT("Action"), AttributeValue(Attributes, TEXT("Action")), TEXT("Executed"));
	TestEqual(TEXT("Actor"), AttributeValue(Attributes, TEXT("Actor")), TEXT("EDA"));
	TestEqual(TEXT("ActorDetail"), AttributeValue(Attributes, TEXT("ActorDetail")), TEXT("Unreal Editor"));
	TestEqual(TEXT("Surface"), AttributeValue(Attributes, TEXT("Surface")), TEXT("Graph"));
	TestEqual(TEXT("Subject"), AttributeValue(Attributes, TEXT("Subject")), TEXT("imageGenerator"));
	TestEqual(TEXT("SubjectDetail"), AttributeValue(Attributes, TEXT("SubjectDetail")), TEXT("genmedia-imagen-4"));
	TestEqual(TEXT("Result"), AttributeValue(Attributes, TEXT("Result")), TEXT("Success"));
	TestEqual(UE::UnrealCanvas::ExternalNames::TelemetrySessionIdAttribute,
		AttributeValue(Attributes, UE::UnrealCanvas::ExternalNames::TelemetrySessionIdAttribute), TEXT("sess-1"));
	TestEqual(TEXT("CanvasId"), AttributeValue(Attributes, TEXT("CanvasId")), TEXT("canvas-1"));
	TestEqual(TEXT("RunId"), AttributeValue(Attributes, TEXT("RunId")), TEXT("run-1"));
	TestEqual(TEXT("ServerVersion"), AttributeValue(Attributes, TEXT("ServerVersion")), TEXT("0.9.0"));

	// Numeric columns must arrive as bare numbers, not quoted strings, or every
	// aggregate query over them silently returns nothing.
	TestEqual(TEXT("SchemaVersion is numeric"), AttributeValue(Attributes, TEXT("SchemaVersion")), TEXT("1"));
	TestEqual(TEXT("Count is numeric"), AttributeValue(Attributes, TEXT("Count")), TEXT("4"));
	TestEqual(TEXT("DurationMs is numeric"), AttributeValue(Attributes, TEXT("DurationMs")), TEXT("8321"));

	return true;
}

/**
 * A sender that omits fields must still produce a full, uniform row. If missing
 * fields dropped their attributes, the analytics rows would be ragged and a
 * dashboard filtering on, say, Surface would silently exclude them.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasTelemetrySparseRecordTest,
	"UnrealCanvas.Bridge.Telemetry.SparseRecordStaysUniform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasTelemetrySparseRecordTest::RunTest(const FString& /*Parameters*/)
{
	const TSharedPtr<FJsonObject> Record = ParseRecord(TEXT(R"({ "type": "Session", "action": "Started" })"));
	TestTrue(TEXT("fixture parses"), Record.IsValid());
	if (!Record.IsValid())
	{
		return false;
	}

	const TArray<FAnalyticsEventAttribute> Attributes = BuildAttributes(Record);
	TestEqual(TEXT("the attribute set is the same size regardless of what was sent"),
		Attributes.Num(), NumAttributes);
	TestEqual(TEXT("absent string reads as empty, not missing"),
		AttributeValue(Attributes, TEXT("Subject")), TEXT(""));
	TestEqual(TEXT("absent number reads as zero"),
		AttributeValue(Attributes, TEXT("Count")), TEXT("0"));

	return true;
}

/**
 * An attribute the Unreal Canvas app invents must NOT reach the provider. This is the
 * mechanism that keeps the database on one schema, so it is asserted rather than
 * left to the reader of the allowlist.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasTelemetryUnknownFieldDroppedTest,
	"UnrealCanvas.Bridge.Telemetry.UnknownFieldIsDropped",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasTelemetryUnknownFieldDroppedTest::RunTest(const FString& /*Parameters*/)
{
	const TSharedPtr<FJsonObject> Record = ParseRecord(
		TEXT(R"({ "type": "Session", "action": "Started", "promptText": "a secret prompt" })"));
	TestTrue(TEXT("fixture parses"), Record.IsValid());
	if (!Record.IsValid())
	{
		return false;
	}

	const TArray<FAnalyticsEventAttribute> Attributes = BuildAttributes(Record);
	for (const FAnalyticsEventAttribute& Attribute : Attributes)
	{
		TestNotEqual(TEXT("no attribute is named after the unlisted field"),
			Attribute.GetName(), FString(TEXT("promptText")));
		TestFalse(TEXT("no attribute carries the unlisted field's value"),
			Attribute.GetValue().Contains(TEXT("a secret prompt")));
	}
	TestEqual(TEXT("the attribute set is unchanged by the extra field"),
		Attributes.Num(), NumAttributes);

	return true;
}

/**
 * Host names the program the bridge runs in whatever the record says, so a sender cannot pass
 * the editor off as the app, and a program it does not list, such as a project's own editor, is Other.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasTelemetryHostTest,
	"UnrealCanvas.Bridge.Telemetry.HostIsTheProgram",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasTelemetryHostTest::RunTest(const FString& /*Parameters*/)
{
	TestEqual(TEXT("the editor is listed"), ToHostName(TEXT("UnrealEditor")), FString(TEXT("UnrealEditor")));
	TestEqual(TEXT("the app is listed in any case"), ToHostName(TEXT("unrealcanvasapp")), FString(TEXT("UnrealCanvasApp")));
	TestEqual(TEXT("a project's own editor is Other"), ToHostName(TEXT("ShooterGameEditor")), FString(OtherHost));
	TestEqual(TEXT("no name is Other"), ToHostName(FString()), FString(OtherHost));

	const TSharedPtr<FJsonObject> Record = ParseRecord(
		TEXT(R"({ "type": "Session", "action": "Started", "host": "spoofed" })"));
	TestTrue(TEXT("fixture parses"), Record.IsValid());
	if (!Record.IsValid())
	{
		return false;
	}

	const TArray<FAnalyticsEventAttribute> Attributes = BuildAttributes(Record);
	int32 NumHostAttributes = 0;
	for (const FAnalyticsEventAttribute& Attribute : Attributes)
	{
		if (Attribute.GetName() == HostAttributeName)
		{
			++NumHostAttributes;
		}
	}
	const FString Host = AttributeValue(Attributes, HostAttributeName);
	AddInfo(FString::Printf(TEXT("Host = %s"), *Host));
	TestEqual(TEXT("exactly one Host attribute"), NumHostAttributes, 1);
	TestEqual(TEXT("Host is this program's"), Host, ToHostName(FApp::GetName()));
	TestFalse(TEXT("Host is never empty"), Host.IsEmpty());

	return true;
}

/** A record with no `type` is unusable to every query, so it must not be recorded. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasTelemetryTypelessRecordTest,
	"UnrealCanvas.Bridge.Telemetry.TypelessRecordIsSkipped",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasTelemetryTypelessRecordTest::RunTest(const FString& /*Parameters*/)
{
	// Exercised through RecordBatch, which owns the skip. Returns 0 either way
	// when analytics is unavailable, so assert only the analytics-on case —
	// otherwise this passes vacuously on a machine with analytics disabled and
	// reports nothing.
	if (!FEngineAnalytics::IsAvailable())
	{
		AddInfo(TEXT("Engine analytics unavailable in this run; skipping the RecordBatch assertion."));
		return true;
	}

	const TSharedPtr<FJsonObject> Payload = ParseRecord(
		TEXT(R"({ "event": "telemetry", "records": [ { "action": "Started" }, { "type": "Session", "action": "Started" } ] })"));
	TestTrue(TEXT("fixture parses"), Payload.IsValid());
	if (!Payload.IsValid())
	{
		return false;
	}

	TestEqual(TEXT("only the typed record is recorded"), FUnrealCanvasBridgeTelemetry::RecordBatch(Payload), 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
