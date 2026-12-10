// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasParamSpec.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "UnrealCanvasServerClient.h"
#include "UnrealCanvasServiceRegistry.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * ParamSpec + service-registry tests.
 *
 * These cover the layer a details panel is built out of, and the assertions are chosen for the ways
 * it can be silently WRONG rather than broken: a param that parses but renders the wrong control, a
 * visibility gate that hides a control the user needs, an option list that differs from the web's by
 * one entry, a default that opens one resolution rung low. None of those throw; all of them are
 * things a screenshot would pass.
 *
 * Helpers live in a NAMED namespace: unity builds fold this module's test files into one translation
 * unit, and an anonymous-namespace `ParseObject` here would collide with the one in
 * UnrealCanvasServerClientTests.cpp.
 */
namespace UnrealCanvasParamSpecTest
{
	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	TArray<TSharedPtr<FJsonValue>> ParseValueArray(const FString& Json)
	{
		TArray<TSharedPtr<FJsonValue>> Array;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Array);
		return Array;
	}

	FString TypeName(EUnrealCanvasParamType Type)
	{
		return FString(UnrealCanvasParamSpec::ToString(Type));
	}

	/** One spec per DSL type, plus a bogus one. Deliberately the shapes real schemas use, including
	 *  the two option spellings and fields the TS type does not declare but live schemas carry. */
	const TCHAR* const AllTypesJson = TEXT(R"JSON([
		{ "key": "aspectRatio", "type": "aspectRatio", "options": ["1:1", "16:9"], "default": "1:1" },
		{ "key": "resolution", "type": "resolution", "options": [{"value":"1k","label":"1K"},{"value":"2k","label":"2K"}], "default": "1k" },
		{ "key": "numOutputs", "type": "count", "min": 1, "max": 4, "default": 1 },
		{ "key": "guidance", "type": "slider", "label": "Guidance", "min": 0, "max": 20, "step": 0.5, "default": 7.5 },
		{ "key": "steps", "type": "number", "label": "Steps", "min": 4, "max": 50, "integer": true },
		{ "key": "seed", "type": "seed" },
		{ "key": "negativePrompt", "type": "negativePrompt", "placeholder": "what to avoid" },
		{ "key": "raw", "type": "toggle", "label": "Raw", "default": false },
		{ "key": "style", "type": "select", "label": "Style", "options": [{"value":"a","label":"A"},"b"], "default": "a" },
		{ "key": "title", "type": "text", "label": "Title", "placeholder": "name it" },
		{ "key": "notes", "type": "textArea", "label": "Notes", "rows": 4, "minHeight": 60 },
		{ "key": "brokenType", "type": "integer", "label": "Broken" },
		{ "type": "select", "label": "no key at all" }
	])JSON");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasParamSpecParseTest, "UnrealCanvas.ParamSpec.Parse", UnrealCanvasTest::Flags)

bool FUnrealCanvasParamSpecParseTest::RunTest(const FString&)
{
	using namespace UnrealCanvasParamSpecTest;

	const TArray<FUnrealCanvasParamSpec> Specs = UnrealCanvasParamSpec::ParseArray(ParseValueArray(AllTypesJson));

	// 13 entries in, 12 out: the key-less one is dropped (nothing could read or write it), the
	// bogus-type one is KEPT. That asymmetry is the contract -- an unreadable type must still reach
	// the user, because a schema with a typo'd discriminator is exactly what needs to be visible.
	TestEqual(TEXT("key-less spec dropped, unknown-type spec kept"), Specs.Num(), 12);

	auto Find = [&Specs](const TCHAR* Key) -> const FUnrealCanvasParamSpec*
	{
		return Specs.FindByPredicate([Key](const FUnrealCanvasParamSpec& Spec) { return Spec.Key == Key; });
	};

	// Every declared type resolves to its own enum -- a table typo would silently collapse two types
	// onto one control.
	const TMap<FString, EUnrealCanvasParamType> Expected = {
		{ TEXT("aspectRatio"),    EUnrealCanvasParamType::AspectRatio },
		{ TEXT("resolution"),     EUnrealCanvasParamType::Resolution },
		{ TEXT("numOutputs"),     EUnrealCanvasParamType::Count },
		{ TEXT("guidance"),       EUnrealCanvasParamType::Slider },
		{ TEXT("steps"),          EUnrealCanvasParamType::Number },
		{ TEXT("seed"),           EUnrealCanvasParamType::Seed },
		{ TEXT("negativePrompt"), EUnrealCanvasParamType::NegativePrompt },
		{ TEXT("raw"),            EUnrealCanvasParamType::Toggle },
		{ TEXT("style"),          EUnrealCanvasParamType::Select },
		{ TEXT("title"),          EUnrealCanvasParamType::Text },
		{ TEXT("notes"),          EUnrealCanvasParamType::TextArea },
		{ TEXT("brokenType"),     EUnrealCanvasParamType::Unknown },
	};
	for (const TPair<FString, EUnrealCanvasParamType>& Pair : Expected)
	{
		const FUnrealCanvasParamSpec* Spec = Find(*Pair.Key);
		if (!Spec)
		{
			AddError(FString::Printf(TEXT("spec '%s' did not parse at all"), *Pair.Key));
			continue;
		}
		TestEqual(*FString::Printf(TEXT("'%s' resolves to %s"), *Pair.Key, *TypeName(Pair.Value)),
			TypeName(Spec->Type), TypeName(Pair.Value));
	}

	// The broken one carries its own spelling, which is the whole reason a client can name it.
	TestEqual(TEXT("unknown type keeps the schema's spelling"), Find(TEXT("brokenType"))->RawType, FString(TEXT("integer")));

	// Both option spellings normalise to value+label, so no renderer branches on which one it has.
	const FUnrealCanvasParamSpec* AspectRatio = Find(TEXT("aspectRatio"));
	TestEqual(TEXT("bare-string options count"), AspectRatio->Options.Num(), 2);
	TestEqual(TEXT("a bare string is its own label"), AspectRatio->Options[0].Label, FString(TEXT("1:1")));
	const FUnrealCanvasParamSpec* Style = Find(TEXT("style"));
	TestEqual(TEXT("mixed option spellings both parse"), Style->Options.Num(), 2);
	TestEqual(TEXT("object option keeps its label"), Style->Options[0].Label, FString(TEXT("A")));
	TestEqual(TEXT("bare option inside an object list labels itself"), Style->Options[1].Label, FString(TEXT("b")));

	// Bounds are optional, not sentinel-valued: `steps` declares no default and a min of 4.
	const FUnrealCanvasParamSpec* Steps = Find(TEXT("steps"));
	TestTrue(TEXT("integer flag is read explicitly"), Steps->bInteger);
	TestFalse(TEXT("a number with no default has none"), Steps->Default.IsValid());
	TestTrue(TEXT("min is set"), Steps->Min.IsSet());
	TestFalse(TEXT("step is unset, not 0"), Steps->Step.IsSet());

	const FUnrealCanvasParamSpec* Notes = Find(TEXT("notes"));
	TestEqual(TEXT("textArea rows"), Notes->Rows, 4);
	TestEqual(TEXT("textArea minHeight"), Notes->MinHeight, 60);

	// The numeric-default special cases. Each one is a bug if it lands on 0 instead.
	TestEqual(TEXT("count opens at its declared default"), Find(TEXT("numOutputs"))->NumericDefault().Get(-99.0), 1.0);
	TestEqual(TEXT("slider opens at its declared default"), Find(TEXT("guidance"))->NumericDefault().Get(-99.0), 7.5);
	TestEqual(TEXT("a defaultless number opens at its floor, not 0"), Steps->NumericDefault().Get(-99.0), 4.0);
	TestEqual(TEXT("seed rests at the re-roll sentinel, not 0"),
		Find(TEXT("seed"))->NumericDefault().Get(-99.0), static_cast<double>(UnrealCanvasSeedRandomSentinel));
	TestFalse(TEXT("a text param has no numeric default"), Find(TEXT("title"))->NumericDefault().IsSet());

	TestTrue(TEXT("count is numeric"), Find(TEXT("numOutputs"))->IsNumeric());
	TestFalse(TEXT("select is not numeric"), Style->IsNumeric());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasParamSpecNumericSelectTest, "UnrealCanvas.ParamSpec.NumericSelect", UnrealCanvasTest::Flags)

/**
 * Which selects have to reach the provider as JSON numbers.
 *
 * This is the failure the whole test cannot see from the UI: every one of these renders the same
 * dropdown and stores the same string, and the difference only shows up as an HTTP 400 from the
 * provider ("expected int, got string") after the request is already paid for. `genmedia-fal-
 * triposplat` is the live example -- it declares `numGaussians` with plain number values and no
 * `numeric` flag, because the web never needed one: it keeps the option's native JSON type.
 */
bool FUnrealCanvasParamSpecNumericSelectTest::RunTest(const FString&)
{
	using namespace UnrealCanvasParamSpecTest;

	const TArray<FUnrealCanvasParamSpec> Specs = UnrealCanvasParamSpec::ParseArray(ParseValueArray(TEXT(R"JSON([
		{ "key": "numGaussians", "type": "select",
		  "options": [{"value":32768,"label":"32K"},{"value":262144,"label":"262K"}], "default": 262144 },
		{ "key": "sampleRate", "type": "select", "numeric": true,
		  "options": [{"value":"24000","label":"24 kHz"},{"value":"48000","label":"48 kHz"}], "default": "24000" },
		{ "key": "style", "type": "select",
		  "options": [{"value":"vivid","label":"Vivid"},{"value":"natural","label":"Natural"}], "default": "vivid" },
		{ "key": "mixed", "type": "select",
		  "options": [{"value":1,"label":"One"},{"value":"auto","label":"Auto"}], "default": "auto" },
		{ "key": "ratio", "type": "aspectRatio", "options": ["1:1", "16:9"], "default": "1:1" },
		{ "key": "free", "type": "select", "label": "no options at all" }
	])JSON")));

	auto Find = [&Specs](const TCHAR* Key) -> const FUnrealCanvasParamSpec*
	{
		return Specs.FindByPredicate([Key](const FUnrealCanvasParamSpec& Spec) { return Spec.Key == Key; });
	};

	TestTrue(TEXT("number-valued options make a select numeric with no flag"), Find(TEXT("numGaussians"))->IsNumeric());
	TestTrue(TEXT("the explicit flag still carries a quoted-value select"), Find(TEXT("sampleRate"))->IsNumeric());
	TestFalse(TEXT("a string-valued select stays a string"), Find(TEXT("style"))->IsNumeric());

	// Ambiguity resolves to quoting, which is the recoverable half of the guess.
	TestFalse(TEXT("a mixed option list is not numeric"), Find(TEXT("mixed"))->IsNumeric());
	TestFalse(TEXT("an option-less select is not numeric"), Find(TEXT("free"))->IsNumeric());
	TestFalse(TEXT("bare-string options are not numeric"), Find(TEXT("ratio"))->IsNumeric());

	// The values still read back as the strings a property bag stores; only the wire type changes.
	TestEqual(TEXT("a number option stringifies without a decimal tail"),
		Find(TEXT("numGaussians"))->Options[1].Value, FString(TEXT("262144")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasParamSpecVisibilityTest, "UnrealCanvas.ParamSpec.Visibility", UnrealCanvasTest::Flags)

bool FUnrealCanvasParamSpecVisibilityTest::RunTest(const FString&)
{
	using namespace UnrealCanvasParamSpecTest;

	const TArray<FUnrealCanvasParamSpec> Specs = UnrealCanvasParamSpec::ParseArray(ParseValueArray(TEXT(R"JSON([
		{ "key": "always", "type": "toggle" },
		{ "key": "onPin", "type": "toggle", "visibleIf": { "anyPinConnected": ["image", "video"] } },
		{ "key": "onMode", "type": "toggle", "visibleIf": { "paramEquals": { "key": "mode", "value": "advanced" } } },
		{ "key": "onCount", "type": "toggle", "visibleIf": { "paramEquals": { "key": "count", "value": 2 } } },
		{ "key": "onBoth", "type": "toggle", "visibleIf": { "and": [
			{ "anyPinConnected": ["image"] },
			{ "paramEquals": { "key": "mode", "value": "advanced" } } ] } },
		{ "key": "onEither", "type": "toggle", "visibleIf": { "or": [
			{ "anyPinConnected": ["audio"] },
			{ "paramEquals": { "key": "mode", "value": "basic" } } ] } },
		{ "key": "onNot", "type": "toggle", "visibleIf": { "not": { "anyPinConnected": ["image"] } } },
		{ "key": "onNonsense", "type": "toggle", "visibleIf": { "whenTheMoonIsFull": true } },
		{ "key": "onDefaulted", "type": "toggle", "visibleIf": { "paramEquals": { "key": "quality", "value": "high" } } },
		{ "key": "quality", "type": "select", "options": ["high", "low"], "default": "high" }
	])JSON")));

	auto Visible = [this, &Specs](const TCHAR* Key, const TSet<FString>& Pins, const FString& ParamsJson) -> bool
	{
		const FUnrealCanvasParamSpec* Spec = Specs.FindByPredicate([Key](const FUnrealCanvasParamSpec& S) { return S.Key == Key; });
		if (!Spec)
		{
			AddError(FString::Printf(TEXT("fixture spec '%s' did not parse"), Key));
			return false;
		}
		FUnrealCanvasVisibilityContext Context;
		Context.ConnectedPinNames = Pins;
		Context.Params = UnrealCanvasParamSpec::FillDefaults(Specs, ParseObject(ParamsJson));
		return Spec->IsVisible(Context);
	};

	const TSet<FString> NoPins;
	const TSet<FString> ImagePin = { TEXT("image") };
	const TSet<FString> VideoPin = { TEXT("video") };
	const FString NoParams = TEXT("{}");
	const FString Advanced = TEXT(R"JSON({"mode":"advanced"})JSON");

	TestTrue(TEXT("no gate is always visible"), Visible(TEXT("always"), NoPins, NoParams));

	TestFalse(TEXT("pin gate hidden with nothing connected"), Visible(TEXT("onPin"), NoPins, NoParams));
	TestTrue(TEXT("pin gate satisfied by the first listed pin"), Visible(TEXT("onPin"), ImagePin, NoParams));
	TestTrue(TEXT("pin gate satisfied by ANY listed pin"), Visible(TEXT("onPin"), VideoPin, NoParams));

	TestFalse(TEXT("param gate hidden when unset"), Visible(TEXT("onMode"), NoPins, NoParams));
	TestTrue(TEXT("param gate satisfied by an exact match"), Visible(TEXT("onMode"), NoPins, Advanced));

	// JS `===` has no coercion, and the web's gate is `===`. A param stored as the STRING "2" must
	// not satisfy a gate on the NUMBER 2 -- a client that compared stringified forms would show a
	// control the web hides, and the two panels would disagree about the same document.
	TestTrue(TEXT("number gate matches a number"), Visible(TEXT("onCount"), NoPins, TEXT(R"JSON({"count":2})JSON")));
	TestFalse(TEXT("number gate does NOT match the string \"2\""),
		Visible(TEXT("onCount"), NoPins, TEXT(R"JSON({"count":"2"})JSON")));
	TestFalse(TEXT("number gate does not match null"), Visible(TEXT("onCount"), NoPins, TEXT(R"JSON({"count":null})JSON")));

	TestFalse(TEXT("and: neither half"), Visible(TEXT("onBoth"), NoPins, NoParams));
	TestFalse(TEXT("and: pin only"), Visible(TEXT("onBoth"), ImagePin, NoParams));
	TestFalse(TEXT("and: param only"), Visible(TEXT("onBoth"), NoPins, Advanced));
	TestTrue(TEXT("and: both"), Visible(TEXT("onBoth"), ImagePin, Advanced));

	TestFalse(TEXT("or: neither"), Visible(TEXT("onEither"), NoPins, Advanced));
	TestTrue(TEXT("or: pin half"), Visible(TEXT("onEither"), TSet<FString>{ TEXT("audio") }, Advanced));
	TestTrue(TEXT("or: param half"), Visible(TEXT("onEither"), NoPins, TEXT(R"JSON({"mode":"basic"})JSON")));

	TestTrue(TEXT("not: inverted when disconnected"), Visible(TEXT("onNot"), NoPins, NoParams));
	TestFalse(TEXT("not: inverted when connected"), Visible(TEXT("onNot"), ImagePin, NoParams));

	// An unreadable gate SHOWS the control. Hiding on a misread loses a param with no trace; showing
	// one that should be hidden is visible and reportable.
	TestTrue(TEXT("an unrecognised gate shape shows the param"), Visible(TEXT("onNonsense"), NoPins, NoParams));

	// The load-bearing one: a select sitting at its default is NOT written to node.params until the
	// user changes it, so a gate on it reads undefined and hides a control that should be showing.
	TestTrue(TEXT("a gate on a param at its unwritten default is satisfied"),
		Visible(TEXT("onDefaulted"), NoPins, NoParams));
	TestFalse(TEXT("...and not satisfied once the user changes it"),
		Visible(TEXT("onDefaulted"), NoPins, TEXT(R"JSON({"quality":"low"})JSON")));

	// FillDefaults fills declared defaults only -- it must not invent values for the rest, or a gate
	// on an undeclared param would start passing.
	const TSharedPtr<FJsonObject> Filled = UnrealCanvasParamSpec::FillDefaults(Specs, ParseObject(TEXT("{}")));
	TestTrue(TEXT("declared default is filled"), Filled->HasField(TEXT("quality")));
	TestFalse(TEXT("undeclared default is not invented"), Filled->HasField(TEXT("mode")));

	const TSharedPtr<FJsonObject> Kept =
		UnrealCanvasParamSpec::FillDefaults(Specs, ParseObject(TEXT(R"JSON({"quality":"low"})JSON")));
	TestEqual(TEXT("a user value is not overwritten by the default"),
		Kept->GetStringField(TEXT("quality")), FString(TEXT("low")));

	// FilterVisible keeps declaration order, which is the render order.
	FUnrealCanvasVisibilityContext Context;
	Context.ConnectedPinNames = ImagePin;
	Context.Params = UnrealCanvasParamSpec::FillDefaults(Specs, ParseObject(Advanced));
	const TArray<FUnrealCanvasParamSpec> VisibleSpecs = UnrealCanvasParamSpec::FilterVisible(Specs, Context);
	TestTrue(TEXT("filtering keeps at least the ungated specs"), VisibleSpecs.Num() >= 2);
	TestEqual(TEXT("filtering preserves declaration order"), VisibleSpecs[0].Key, FString(TEXT("always")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasParamSpecInferTest, "UnrealCanvas.ParamSpec.Infer", UnrealCanvasTest::Flags)

/**
 * The last-resort spec, for the params NOTHING declares.
 *
 * Worth a test of its own because it is the difference between a details panel that describes a Text
 * Input and one that lets a user change it -- a `textInput` has no service category, so every one of
 * its params (`markdown`, `mode`, `fontSize`, `color`) reaches the caller through here.
 *
 * The two assertions with teeth are the refusals and the float. A value this build cannot edit must
 * come back FALSE so the caller keeps a read-only row: an Unknown spec renders as "unrecognised type
 * ''", which accuses the document of a defect it does not have. And a whole number must infer as a
 * FLOAT, because the alternative -- integer when the value has no fractional part -- puts a float
 * param that happens to sit at 1 behind a spinner that rounds every later edit.
 */
bool FUnrealCanvasParamSpecInferTest::RunTest(const FString&)
{
	using namespace UnrealCanvasParamSpecTest;

	FUnrealCanvasParamSpec Spec;

	TestTrue(TEXT("a string infers"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("markdown"),
			MakeShared<FJsonValueString>(TEXT("a prompt")), Spec));
	TestEqual(TEXT("a one-line string is a text box"), TypeName(Spec.Type), FString(TEXT("text")));
	TestEqual(TEXT("and it is keyed on the param it edits"), Spec.Key, FString(TEXT("markdown")));

	TestTrue(TEXT("a multi-line string infers"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("markdown"),
			MakeShared<FJsonValueString>(TEXT("line one\nline two")), Spec));
	TestEqual(TEXT("a string carrying a newline is a text AREA"),
		TypeName(Spec.Type), FString(TEXT("textArea")));

	// Not a length test, deliberately: growing the control on a threshold would reflow the panel as
	// the user types past it.
	TestTrue(TEXT("a long single-line string infers"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("markdown"),
			MakeShared<FJsonValueString>(FString::ChrN(400, TEXT('x'))), Spec));
	TestEqual(TEXT("length alone does not make it multi-line"),
		TypeName(Spec.Type), FString(TEXT("text")));

	TestTrue(TEXT("a number infers"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("fontSize"), MakeShared<FJsonValueNumber>(14.0), Spec));
	TestEqual(TEXT("a number is a spinner"), TypeName(Spec.Type), FString(TEXT("number")));
	TestFalse(TEXT("a whole number still infers as a float -- see the header"), Spec.bInteger);

	TestTrue(TEXT("a boolean infers"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("wrap"), MakeShared<FJsonValueBoolean>(true), Spec));
	TestEqual(TEXT("a boolean is a toggle"), TypeName(Spec.Type), FString(TEXT("toggle")));

	// The refusals. Each one keeps the caller's read-only row rather than producing a control that
	// would write the wrong shape into the document.
	TestFalse(TEXT("an array does not infer"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("options"),
			MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>()), Spec));
	TestFalse(TEXT("an object does not infer"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("faceLayout"),
			MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), Spec));
	TestFalse(TEXT("null does not infer"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("faceLayout"), MakeShared<FJsonValueNull>(), Spec));
	TestFalse(TEXT("a missing value does not infer"),
		UnrealCanvasParamSpec::InferSpecFromValue(TEXT("absent"), nullptr, Spec));
	TestFalse(TEXT("an unnamed param does not infer"),
		UnrealCanvasParamSpec::InferSpecFromValue(FString(), MakeShared<FJsonValueString>(TEXT("x")), Spec));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasServiceRegistryParseTest, "UnrealCanvas.ServiceRegistry.Parse", UnrealCanvasTest::Flags)

bool FUnrealCanvasServiceRegistryParseTest::RunTest(const FString&)
{
	// A miniature of the real payload: one image generator with image input, one without, video
	// generators (one already carrying a provider-native "auto"), a retired model with a successor, an
	// unavailable auth profile, and a schema that is not an object at all.
	const FString Json = TEXT(R"JSON({
		"services": {
			"img-with-input": {
				"label": "Img With Input", "category": "image-generator", "auth": "ok", "provider": "p",
				"imageSlots": [{"key":"image","label":"Image","required":true}],
				"params": [{ "key": "aspectRatio", "type": "aspectRatio", "options": ["1:1","16:9"], "default": "1:1" }]
			},
			"img-no-input": {
				"label": "Img No Input", "category": "image-generator", "auth": "ok", "provider": "p",
				"params": [{ "key": "aspectRatio", "type": "aspectRatio", "options": ["1:1","16:9"], "default": "16:9" }]
			},
			"vid-plain": {
				"label": "Vid Plain", "category": "video-generator", "auth": "ok", "provider": "p",
				"durations": ["4","8"], "resolutions": ["480p","720p","1080p"],
				"aspectRatios": ["16:9","9:16"], "supportsLoop": true,
				"pins": [{ "id": "image", "label": "Reference", "dataType": "image", "semantic": "reference",
				           "variadic": { "min": 0, "max": 4, "defaultCount": 1 } },
				         { "id": "gated", "dataType": "text", "visibleIf": { "anyPinConnected": ["image"] } }],
				"params": [{ "key": "prompt", "type": "textArea", "label": "Prompt" }]
			},
			"vid-native-auto": {
				"label": "Vid Native Auto", "category": "video-generator", "auth": "ok", "provider": "p",
				"aspectRatios": ["auto","16:9"], "maxImageSlots": 1, "params": []
			},
			"vid-no-input": {
				"label": "Vid No Input", "category": "video-generator", "auth": "ok", "provider": "p",
				"aspectRatios": ["16:9"], "params": []
			},
			"vid-retired": {
				"label": "Vid Retired", "category": "video-generator", "auth": "ok", "provider": "p",
				"aspectRatios": ["16:9"], "params": []
			},
			"vid-unavailable": {
				"label": "Vid Unavailable", "category": "video-generator", "auth": "missing", "provider": "p",
				"aspectRatios": ["16:9"], "params": []
			},
			"not-an-object": 42
		},
		"authStatus": {
			"ok": { "available": true, "credentialKey": "k" },
			"missing": { "available": false, "credentialKey": "k2" }
		},
		"lifecycle": {
			"vid-retired": { "status": "retired", "retiresAt": "2026-01-01",
			                 "replacedBy": ["img-with-input", "vid-plain"], "reason": "moved" }
		},
		"effectivePolicies": {
			"vid-plain": { "approvalStatus": "Approved" },
			"vid-retired": { "approvalStatus": "Unreviewed" }
		}
	})JSON");

	FUnrealCanvasServiceRegistry Registry;
	FText Error;
	if (!TestTrue(TEXT("registry parses"), Registry.ParseFromJson(Json, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// The junk entry is skipped; the other seven survive. One malformed schema must not blank the
	// catalog -- these are partly agent-authored and one of them WILL be wrong someday.
	TestEqual(TEXT("unreadable schema skipped, rest kept"), Registry.Num(), 7);
	TestNull(TEXT("junk schema is absent"), Registry.FindService(TEXT("not-an-object")));

	// -- Auto aspect ratio, per category, gated on image input --
	const FUnrealCanvasServiceSchema* WithInput = Registry.FindService(TEXT("img-with-input"));
	const FUnrealCanvasServiceSchema* NoInput = Registry.FindService(TEXT("img-no-input"));
	if (!WithInput || !NoInput)
	{
		AddError(TEXT("image generators missing from the registry"));
		return false;
	}
	TestTrue(TEXT("an imageSlot counts as image input"), WithInput->AcceptsImageInput());
	TestFalse(TEXT("a model declaring nothing takes no image input"), NoInput->AcceptsImageInput());

	const FUnrealCanvasParamSpec& InjectedSpec = WithInput->Params[0];
	TestEqual(TEXT("Auto is prepended, not appended"), InjectedSpec.Options[0].Value, UnrealCanvasAspectRatio::MatchInput);
	TestEqual(TEXT("Auto does not displace the declared ratios"), InjectedSpec.Options.Num(), 3);
	TestTrue(TEXT("Auto becomes the default for an image-to-image model"),
		InjectedSpec.Default.IsValid() && InjectedSpec.Default->AsString() == UnrealCanvasAspectRatio::MatchInput);

	// The negative half matters as much: forcing Auto on a text-to-image model would leave its
	// dropdown displaying a value its own option list filters out.
	TestEqual(TEXT("no image input: option list untouched"), NoInput->Params[0].Options.Num(), 2);
	TestEqual(TEXT("no image input: declared default untouched"),
		NoInput->Params[0].Default->AsString(), FString(TEXT("16:9")));

	// -- Legacy video params --
	const FUnrealCanvasServiceSchema* Video = Registry.FindService(TEXT("vid-plain"));
	const TArray<FUnrealCanvasParamSpec> Legacy = Video->GetLegacyVideoParams();
	if (!TestEqual(TEXT("four legacy fields synthesize four specs"), Legacy.Num(), 4))
	{
		return false;
	}
	TestEqual(TEXT("legacy order: duration first"), Legacy[0].Key, FString(TEXT("duration")));
	TestEqual(TEXT("legacy order: resolution second"), Legacy[1].Key, FString(TEXT("resolution")));
	TestEqual(TEXT("legacy order: aspectRatio third"), Legacy[2].Key, FString(TEXT("aspectRatio")));
	TestEqual(TEXT("legacy order: loop last"), Legacy[3].Key, FString(TEXT("loop")));
	TestEqual(TEXT("duration defaults to the FIRST entry"), Legacy[0].Default->AsString(), FString(TEXT("4")));
	// The odd one, copied on purpose: the web does `resolutions[1] ?? resolutions[0]`.
	TestEqual(TEXT("resolution defaults to the SECOND entry"), Legacy[1].Default->AsString(), FString(TEXT("720p")));
	TestTrue(TEXT("loop is a toggle defaulting to false"),
		Legacy[3].Type == EUnrealCanvasParamType::Toggle && !Legacy[3].Default->AsBool());
	TestTrue(TEXT("synthesized aspectRatio carries no label (the renderer owns it)"), Legacy[2].Label.IsEmpty());

	// This is the ordering assertion: the injection has to have happened BEFORE synthesis reads
	// `aspectRatios`, or a video model quietly offers a shorter list than the web's.
	TestEqual(TEXT("video Auto reaches the synthesized spec"), Legacy[2].Options[0].Value, UnrealCanvasAspectRatio::MatchInput);
	TestEqual(TEXT("video Auto is also the synthesized default"),
		Legacy[2].Default->AsString(), UnrealCanvasAspectRatio::MatchInput);

	const FUnrealCanvasServiceSchema* NativeAuto = Registry.FindService(TEXT("vid-native-auto"));
	TestEqual(TEXT("a provider-native auto is not stacked with the sentinel"), NativeAuto->AspectRatios.Num(), 2);
	TestEqual(TEXT("...and stays first"), NativeAuto->AspectRatios[0], FString(TEXT("auto")));
	TestTrue(TEXT("maxImageSlots alone counts as image input"), NativeAuto->AcceptsImageInput());

	const FUnrealCanvasServiceSchema* VideoNoInput = Registry.FindService(TEXT("vid-no-input"));
	TestEqual(TEXT("video with no image input gets no sentinel"), VideoNoInput->AspectRatios.Num(), 1);

	// -- Effective params: legacy first, then declared --
	const TArray<FUnrealCanvasParamSpec> Effective = Video->GetEffectiveParams();
	if (TestEqual(TEXT("effective = 4 legacy + 1 declared"), Effective.Num(), 5))
	{
		TestEqual(TEXT("declared params come after legacy ones"), Effective[4].Key, FString(TEXT("prompt")));
	}

	// A schema that MIGRATES a legacy field into `params` must render once, at the legacy position,
	// with the declared definition. No live schema does this yet; the merge is what lets one start.
	FUnrealCanvasServiceRegistry Migrated;
	FText MigrateError;
	const bool bMigratedParsed = Migrated.ParseFromJson(TEXT(R"JSON({"services":{"v":{
		"label":"V","category":"video-generator","auth":"ok",
		"durations":["4","8"],
		"params":[{"key":"duration","type":"select","label":"Clip length","options":[{"value":"12","label":"12s"}],"default":"12"}]}}})JSON"),
		MigrateError);
	if (TestTrue(TEXT("migrated-schema fixture parses"), bMigratedParsed))
	{
		const TArray<FUnrealCanvasParamSpec> MigratedSpecs = Migrated.FindService(TEXT("v"))->GetEffectiveParams();
		if (TestEqual(TEXT("a migrated key renders once, not twice"), MigratedSpecs.Num(), 1))
		{
			TestEqual(TEXT("the declared definition wins"), MigratedSpecs[0].Label, FString(TEXT("Clip length")));
			TestEqual(TEXT("...and keeps the legacy position"), MigratedSpecs[0].Key, FString(TEXT("duration")));
		}
	}

	// -- Pins --
	if (TestEqual(TEXT("pins parse"), Video->Pins.Num(), 2))
	{
		TestEqual(TEXT("a pin's ENGINE key is its id"), Video->Pins[0].Id, FString(TEXT("image")));
		TestEqual(TEXT("a pin's label is separate"), Video->Pins[0].GetDisplayName(), FString(TEXT("Reference")));
		TestTrue(TEXT("variadic pin is flagged"), Video->Pins[0].bVariadic);
		TestEqual(TEXT("variadic capacity is its max, not 1"), Video->Pins[0].GetCapacity(), 4);
		TestEqual(TEXT("label falls back to id"), Video->Pins[1].GetDisplayName(), FString(TEXT("gated")));
		TestTrue(TEXT("a pin's own visibleIf parses"),
			Video->Pins[1].Visibility.Op == FUnrealCanvasVisibility::EOp::AnyPinConnected);
	}
	// One variadic image pin (max 4) and no slots: the reference count comes from the pin.
	TestEqual(TEXT("reference capacity from a variadic pin"), Video->GetMaxReferenceImages(), 4);
	TestEqual(TEXT("reference capacity from a named slot"), WithInput->GetMaxReferenceImages(), 1);
	TestEqual(TEXT("no image input means zero references"), NoInput->GetMaxReferenceImages(), 0);

	// -- Availability, lifecycle, policy --
	TestTrue(TEXT("known-available auth"), Registry.IsAuthAvailable(TEXT("ok")));
	TestFalse(TEXT("known-unavailable auth"), Registry.IsAuthAvailable(TEXT("missing")));
	// An older server sends no authStatus at all; reading that as "nothing works" would empty every
	// dropdown in the editor.
	TestTrue(TEXT("unknown auth profile defaults to available"), Registry.IsAuthAvailable(TEXT("never-heard-of-it")));

	TestTrue(TEXT("retired status is read"),
		Registry.GetLifecycle(TEXT("vid-retired")).Status == EUnrealCanvasLifecycleStatus::Retired);
	TestTrue(TEXT("an unlisted schema is active"),
		Registry.GetLifecycle(TEXT("vid-plain")).Status == EUnrealCanvasLifecycleStatus::Active);
	// The successor must share the category: the first replacedBy entry here is an IMAGE model, and
	// swapping a video node onto it would be worse than leaving it deprecated.
	TestEqual(TEXT("replacement skips a cross-category successor"),
		Registry.ResolveReplacement(TEXT("vid-retired")), FString(TEXT("vid-plain")));

	TestEqual(TEXT("declared policy is read"),
		Registry.GetApprovalStatus(TEXT("vid-plain")).ToString(), FString(TEXT("Approved")));
	TestEqual(TEXT("an unstated policy is Unreviewed"),
		Registry.GetApprovalStatus(TEXT("img-with-input")).ToString(), FString(TEXT("Unreviewed")));

	TestTrue(TEXT("a live model is runnable"),
		Registry.GetExecutability(TEXT("vid-plain"), false) == EUnrealCanvasExecutability::Allowed);
	TestTrue(TEXT("a retired model is not, even without strict approval"),
		Registry.GetExecutability(TEXT("vid-retired"), false) == EUnrealCanvasExecutability::SchemaRetired);
	TestTrue(TEXT("an unknown id is not available"),
		Registry.GetExecutability(TEXT("nope"), false) == EUnrealCanvasExecutability::SchemaNotAvailable);
	TestTrue(TEXT("Unreviewed is fine when approval is not strict"),
		Registry.GetExecutability(TEXT("img-with-input"), false) == EUnrealCanvasExecutability::Allowed);
	TestTrue(TEXT("Unreviewed is blocked when approval IS strict"),
		Registry.GetExecutability(TEXT("img-with-input"), true) == EUnrealCanvasExecutability::SchemaNotApproved);
	TestTrue(TEXT("Approved survives strict approval"),
		Registry.GetExecutability(TEXT("vid-plain"), true) == EUnrealCanvasExecutability::Allowed);

	// -- The picker --
	const TArray<const FUnrealCanvasServiceSchema*> Videos = Registry.GetServicesInCategory(FName(TEXT("video-generator")));
	TestEqual(TEXT("unavailable models are hidden from the category"), Videos.Num(), 4);
	TestEqual(TEXT("...and offered when asked for"),
		Registry.GetServicesInCategory(FName(TEXT("video-generator")), true).Num(), 5);
	if (Videos.Num() > 0)
	{
		TestEqual(TEXT("category is sorted by label"), Videos[0]->Id, FString(TEXT("vid-native-auto")));
	}

	const TArray<FUnrealCanvasModelPickerEntry> Entries =
		Registry.GetModelPickerEntries(FName(TEXT("video-generator")), false, TEXT("vid-plain"));
	TestEqual(TEXT("picker covers the available models"), Entries.Num(), 4);
	const FUnrealCanvasModelPickerEntry* Retired =
		Entries.FindByPredicate([](const FUnrealCanvasModelPickerEntry& E) { return E.Id == TEXT("vid-retired"); });
	// Offered but not selectable: a node already set to a retired model has to show what it is on.
	if (TestNotNull(TEXT("a retired model is still listed"), Retired))
	{
		TestFalse(TEXT("...but cannot be chosen"), Retired->bSelectable);
		TestFalse(TEXT("...and says why"), Retired->UnselectableReason.IsEmpty());
	}
	const FUnrealCanvasModelPickerEntry* Recommended =
		Entries.FindByPredicate([](const FUnrealCanvasModelPickerEntry& E) { return E.bRecommended; });
	TestTrue(TEXT("the recommended model is marked"), Recommended && Recommended->Id == TEXT("vid-plain"));

	// -- Auto-spelling harmonization --
	const TArray<FString> ScenarioRatios = { TEXT("adaptive"), TEXT("16:9") };
	TestEqual(TEXT("the sentinel maps onto a provider-native spelling"),
		UnrealCanvasAspectRatio::Harmonize(UnrealCanvasAspectRatio::MatchInput, ScenarioRatios), FString(TEXT("adaptive")));
	TestEqual(TEXT("a concrete ratio passes through"),
		UnrealCanvasAspectRatio::Harmonize(TEXT("16:9"), ScenarioRatios), FString(TEXT("16:9")));
	TestEqual(TEXT("an Auto with no Auto flavour available passes through for the caller to clamp"),
		UnrealCanvasAspectRatio::Harmonize(UnrealCanvasAspectRatio::MatchInput, TArray<FString>{ TEXT("16:9") }),
		UnrealCanvasAspectRatio::MatchInput);
	TestTrue(TEXT("all three spellings are Auto"),
		UnrealCanvasAspectRatio::IsAuto(TEXT("match")) && UnrealCanvasAspectRatio::IsAuto(TEXT("auto"))
			&& UnrealCanvasAspectRatio::IsAuto(TEXT("adaptive")));
	TestFalse(TEXT("a ratio is not Auto"), UnrealCanvasAspectRatio::IsAuto(TEXT("16:9")));

	// -- Dispatch resolution --
	// The sentinel is ours and no provider accepts it; the two native spellings are theirs and must
	// survive. The square-first rule matches the web's fallback for an unconnected generator.
	const TArray<FString> ImageRatios = { TEXT("match"), TEXT("16:9"), TEXT("1:1"), TEXT("9:16") };
	TestEqual(TEXT("the sentinel resolves to the square the provider offers"),
		UnrealCanvasAspectRatio::ResolveForDispatch(UnrealCanvasAspectRatio::MatchInput, ImageRatios), FString(TEXT("1:1")));
	TestEqual(TEXT("...and to the first concrete option when there is no square"),
		UnrealCanvasAspectRatio::ResolveForDispatch(UnrealCanvasAspectRatio::MatchInput,
			TArray<FString>{ TEXT("match"), TEXT("21:9"), TEXT("9:16") }), FString(TEXT("21:9")));
	TestEqual(TEXT("a provider's own Auto is left alone"),
		UnrealCanvasAspectRatio::ResolveForDispatch(TEXT("adaptive"), ImageRatios), FString(TEXT("adaptive")));
	TestEqual(TEXT("a concrete ratio is left alone"),
		UnrealCanvasAspectRatio::ResolveForDispatch(TEXT("9:16"), ImageRatios), FString(TEXT("9:16")));
	TestEqual(TEXT("with nothing concrete on offer the sentinel goes out rather than a guess"),
		UnrealCanvasAspectRatio::ResolveForDispatch(UnrealCanvasAspectRatio::MatchInput, TArray<FString>{ TEXT("match") }),
		UnrealCanvasAspectRatio::MatchInput);

	// -- Matching the input image --
	// What the sentinel promises. A tall reference that came back square is the bug this pins down.
	TestEqual(TEXT("a tall input resolves to the tall ratio"),
		UnrealCanvasAspectRatio::ResolveForDispatch(UnrealCanvasAspectRatio::MatchInput, ImageRatios, FIntPoint(540, 1100)),
		FString(TEXT("9:16")));
	TestEqual(TEXT("a wide input resolves to the wide ratio"),
		UnrealCanvasAspectRatio::ResolveForDispatch(UnrealCanvasAspectRatio::MatchInput, ImageRatios, FIntPoint(1920, 1080)),
		FString(TEXT("16:9")));
	TestEqual(TEXT("an input between two ratios takes the nearer one, not the square default"),
		UnrealCanvasAspectRatio::ResolveForDispatch(UnrealCanvasAspectRatio::MatchInput,
			TArray<FString>{ TEXT("match"), TEXT("1:1"), TEXT("3:2"), TEXT("21:9") }, FIntPoint(1400, 1000)),
		FString(TEXT("3:2")));
	TestEqual(TEXT("the input size never rewrites a chosen ratio"),
		UnrealCanvasAspectRatio::ResolveForDispatch(TEXT("16:9"), ImageRatios, FIntPoint(540, 1100)), FString(TEXT("16:9")));
	TestEqual(TEXT("...nor a provider's own Auto"),
		UnrealCanvasAspectRatio::ResolveForDispatch(TEXT("adaptive"), ImageRatios, FIntPoint(540, 1100)),
		FString(TEXT("adaptive")));
	TestEqual(TEXT("an unknown input size keeps the square fallback"),
		UnrealCanvasAspectRatio::ResolveForDispatch(UnrealCanvasAspectRatio::MatchInput, ImageRatios, FIntPoint(0, 1100)),
		FString(TEXT("1:1")));

	// Negative tests on the whole parser, so this suite can fail: no `services` object is fatal, and
	// so is a services object with nothing readable in it.
	FUnrealCanvasServiceRegistry Empty;
	FText EmptyError;
	TestFalse(TEXT("a payload with no services is rejected"),
		Empty.ParseFromJson(TEXT(R"JSON({"authStatus":{}})JSON"), EmptyError));
	TestFalse(TEXT("...and explains itself"), EmptyError.IsEmpty());
	TestFalse(TEXT("a payload whose services are ALL junk is rejected"),
		Empty.ParseFromJson(TEXT(R"JSON({"services":{"a":1,"b":2}})JSON"), EmptyError));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasServiceRegistryLiveTest, "UnrealCanvas.ServiceRegistry.Live", UnrealCanvasTest::Flags)

bool FUnrealCanvasServiceRegistryLiveTest::RunTest(const FString&)
{
	// The fixture above proves the rules; this proves the rules match the CATALOG. Every param of
	// every live schema has to land on a control, and the ones that would not are exactly the
	// interesting finding -- an unknown type here means the details panel has a hole in it.
	FUnrealCanvasServerClient& Client = FUnrealCanvasServerClient::Get();
	const FUnrealCanvasResponse Response = Client.GetJsonBlocking(TEXT("/api/services/registry"), 15.f);

	if (Response.Error == EUnrealCanvasRequestError::Unreachable)
	{
		AddInfo(FString::Printf(
			TEXT("SKIP: no server at %s. Start one (npm run dev:server) or set UNREALCANVAS_SERVER_URL / -UnrealCanvasServerUrl=."),
			*Client.GetBaseUrl()));
		return true;
	}
	if (!TestTrue(TEXT("GET /api/services/registry succeeded"), Response.bSuccess))
	{
		AddError(Response.ErrorText.ToString());
		return false;
	}

	FUnrealCanvasServiceRegistry Registry;
	FText Error;
	if (!TestTrue(TEXT("live registry parses"), Registry.ParseFromJson(Response.Body, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("live registry has services"), Registry.Num() > 0);

	TMap<FString, int32> TypeCounts;
	TArray<FString> CategoryReport;
	TArray<FString> UnknownTypes;
	int32 TotalParams = 0;
	int32 KeylessSpecs = 0;
	int32 CoveredSchemas = 0;

	// Mirrors the web frontend repo's ServiceCategory union (src/lib/services/registryTypes.ts):
	// text-generator arrived with the schematized llm work, texture-generator with its one
	// schema. The coverage assert below is what catches the NEXT category this list misses.
	const TArray<FName> Categories = {
		FName(TEXT("image-generator")), FName(TEXT("video-generator")), FName(TEXT("mesh-generator")),
		FName(TEXT("splat-generator")), FName(TEXT("audio-generator")), FName(TEXT("image-upscaler")),
		FName(TEXT("video-upscaler")), FName(TEXT("rigging")),
		FName(TEXT("text-generator")), FName(TEXT("texture-generator")) };

	for (const FName Category : Categories)
	{
		// Unavailable models included: a schema whose credential is missing on THIS machine still has
		// to parse, or the sweep would pass by not looking.
		const TArray<const FUnrealCanvasServiceSchema*> Schemas = Registry.GetServicesInCategory(Category, true);
		CategoryReport.Add(FString::Printf(TEXT("%s %d"), *Category.ToString(), Schemas.Num()));
		CoveredSchemas += Schemas.Num();

		for (const FUnrealCanvasServiceSchema* Schema : Schemas)
		{
			for (const FUnrealCanvasParamSpec& Spec : Schema->GetEffectiveParams())
			{
				++TotalParams;
				TypeCounts.FindOrAdd(UnrealCanvasParamSpecTest::TypeName(Spec.Type))++;
				if (Spec.Key.IsEmpty())
				{
					++KeylessSpecs;
				}
				if (Spec.Type == EUnrealCanvasParamType::Unknown)
				{
					UnknownTypes.Add(FString::Printf(TEXT("%s.%s (type \"%s\")"), *Schema->Id, *Spec.Key, *Spec.RawType));
				}
			}

			// Every schema must render a model row, which needs a label.
			TestFalse(*FString::Printf(TEXT("%s has a display label"), *Schema->Id), Schema->GetDisplayLabel().IsEmpty());
		}
	}

	// A category this list does not know about would be invisible above, which is how a whole node
	// family silently loses its model dropdown.
	TestEqual(TEXT("every live schema falls into a known category"), CoveredSchemas, Registry.Num());
	TestEqual(TEXT("no live spec is key-less"), KeylessSpecs, 0);
	if (UnknownTypes.Num() > 0)
	{
		// Reported, not silently tolerated -- but as INFO, because the honest-failure row is the
		// designed response to it and a broken schema in the catalog is not this editor's bug.
		AddInfo(FString::Printf(TEXT("Params with an unrecognised type (%d): %s"),
			UnknownTypes.Num(), *FString::Join(UnknownTypes, TEXT(", "))));
	}

	TArray<FString> TypeReport;
	for (const TPair<FString, int32>& Pair : TypeCounts)
	{
		TypeReport.Add(FString::Printf(TEXT("%s %d"), *Pair.Key, Pair.Value));
	}
	TypeReport.Sort();
	CategoryReport.Sort();

	AddInfo(FString::Printf(TEXT("Live catalog: %d schemas, %d effective params. Categories: %s. Types: %s."),
		Registry.Num(), TotalParams, *FString::Join(CategoryReport, TEXT(", ")), *FString::Join(TypeReport, TEXT(", "))));

	// Spot-check the two client-side projections against the live catalog rather than a fixture: at
	// least one image-to-image model must offer Auto, and at least one video model must synthesize
	// its legacy controls. If either drops to zero, a projection stopped firing.
	int32 ImageWithAuto = 0;
	for (const FUnrealCanvasServiceSchema* Schema : Registry.GetServicesInCategory(FName(TEXT("image-generator")), true))
	{
		const bool bOffersAuto = Schema->Params.ContainsByPredicate([](const FUnrealCanvasParamSpec& Spec)
		{
			return Spec.Type == EUnrealCanvasParamType::AspectRatio
				&& Spec.Options.ContainsByPredicate(
					[](const FUnrealCanvasParamOption& Option) { return Option.Value == UnrealCanvasAspectRatio::MatchInput; });
		});
		ImageWithAuto += bOffersAuto ? 1 : 0;
	}
	int32 VideoWithLegacy = 0;
	for (const FUnrealCanvasServiceSchema* Schema : Registry.GetServicesInCategory(FName(TEXT("video-generator")), true))
	{
		VideoWithLegacy += Schema->GetLegacyVideoParams().Num() >= 3 ? 1 : 0;
	}
	TestTrue(TEXT("live image generators offer the Auto aspect ratio"), ImageWithAuto > 0);
	TestTrue(TEXT("live video generators synthesize their legacy controls"), VideoWithLegacy > 0);
	AddInfo(FString::Printf(TEXT("Projections: %d image models offer Auto, %d video models synthesize 3+ legacy controls."),
		ImageWithAuto, VideoWithLegacy));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
