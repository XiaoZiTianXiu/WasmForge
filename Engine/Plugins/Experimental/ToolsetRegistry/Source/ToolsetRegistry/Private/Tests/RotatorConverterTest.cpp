// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RotatorConverterTest.h"

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"

#include "ScopedSpatialConverterAxisOverride.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/RotatorConverter.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FToolsetRotatorConverterSpec, "AIAssistant.ToolsetRegistry.RotatorConverterSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetRotatorConverterSpec)

void FToolsetRotatorConverterSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

	It("Reports an unknown key beside left/up/forward keys instead of dropping it", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);

		FProperty* Property = FRotatorConverterTest::StaticStruct()->FindPropertyByName("TestRotator");
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("left"), 2.0);
		Json->SetNumberField(TEXT("upp"), 3.0);
		TArray<FJsonImportDiagnostic> Diagnostics;

		FRotatorConverterTest Value;
		TestTrue("Imported", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, &Value.TestRotator, nullptr, &Diagnostics));
		if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
		{
			TestEqual("Unmatched key", Diagnostics[0].JsonKey, FString(TEXT("upp")));
		}
	});

	It("Requires every axis of a provided rotator when asked to, in FRU display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		FProperty* Property = FRotatorConverterTest::StaticStruct()->FindPropertyByName("TestRotator");
		const TSharedRef<FJsonObject> Partial = MakeShared<FJsonObject>();
		Partial->SetNumberField(TEXT("yaw"), 60.0);
		UE::ToolsetRegistry::FToolsetJsonImportContext Strict;
		Strict.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;

		FRotatorConverterTest Value;
		Value.TestRotator = FRotator(10.0, 20.0, 30.0);
		FText FailReason;
		TestFalse("Rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(Partial), Property, &Value.TestRotator, nullptr, nullptr, Strict.ImportFlags, &FailReason));
		TestTrue("Names the missing member", FailReason.ToString().Contains(TEXT("Missing JSON value named Pitch")));
		// An empty object is just as incomplete.
		FText EmptyFailReason;
		TestFalse("Empty rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), Property, &Value.TestRotator, nullptr, nullptr, Strict.ImportFlags, &EmptyFailReason));
		TestTrue("Names the missing members", EmptyFailReason.ToString().Contains(TEXT("Missing JSON value named Pitch")));
	});

	It("Requires every axis of a provided rotator when asked to, in LeftUpForward display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);

		FProperty* Property = FRotatorConverterTest::StaticStruct()->FindPropertyByName("TestRotator");
		const TSharedRef<FJsonObject> Partial = MakeShared<FJsonObject>();
		Partial->SetNumberField(TEXT("up"), 60.0);
		UE::ToolsetRegistry::FToolsetJsonImportContext Strict;
		Strict.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;

		FRotatorConverterTest Value;
		FText FailReason;
		TestFalse("Rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(Partial), Property, &Value.TestRotator, nullptr, nullptr, Strict.ImportFlags, &FailReason));
		TestTrue("Names the missing axes", FailReason.ToString().Contains(TEXT("missing: left, forward")));
		// An empty object is just as incomplete.
		FText EmptyFailReason;
		TestFalse("Empty rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), Property, &Value.TestRotator, nullptr, nullptr, Strict.ImportFlags, &EmptyFailReason));
		TestTrue("Names the missing members", EmptyFailReason.ToString().Contains(TEXT("missing: left, up, forward")));
	});

	It("Claims every FRotator property, unconditionally", [this]()
	{
		UStruct* Struct = FRotatorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestRotator");

		UE::ToolsetRegistry::FToolsetRotatorConverter Converter;
		TestTrue("Rotator claimed", Converter.CanConvertProperty(Property));
	});

	// An optional's schema stops at its own default, so the axes of the rotator inside it carry none.
	auto TestNoAxisDefaultsUnderOptional = [this](EAxisList::Type DisplayMode, const TArray<FString>& AxisNames)
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(DisplayMode);

		UStruct* Struct = FRotatorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestOptionalRotator");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Property);
		const TSharedPtr<FJsonObject>* Axes = nullptr;
		if (!TestTrue("Schema", Schema.IsValid()) ||
			!TestTrue("Axes", Schema->TryGetObjectField(TEXT("properties"), Axes)))
		{
			return;
		}
		for (const FString& Name : AxisNames)
		{
			const TSharedPtr<FJsonObject>* Axis = nullptr;
			if (TestTrue(*Name, (*Axes)->TryGetObjectField(Name, Axis)))
			{
				TestFalse(*(Name + TEXT(" has no default")), (*Axis)->HasField(TEXT("default")));
			}
		}
	};

	It("Advertises no axis defaults under an optional FRotator in FRU display mode", [this, TestNoAxisDefaultsUnderOptional]()
	{
		TestNoAxisDefaultsUnderOptional(EAxisList::XYZ, { TEXT("pitch"), TEXT("yaw"), TEXT("roll") });
	});

	It("Advertises no axis defaults under an optional FRotator in LeftUpForward display mode", [this, TestNoAxisDefaultsUnderOptional]()
	{
		TestNoAxisDefaultsUnderOptional(EAxisList::LeftUpForward, { TEXT("left"), TEXT("up"), TEXT("forward") });
	});

	It("Round-trips an FRotator through JSON in FRU display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		FRotatorConverterTest TestIn;
		TestIn.TestRotator = FRotator(10.0, 20.0, 30.0);

		UStruct* Struct = FRotatorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestRotator");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestRotator);
		if (!TestTrue("Json", OutJson.IsValid())) return;

		FRotatorConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestRotator));
		TestEqual("Round trip", TestOut.TestRotator, TestIn.TestRotator);
	});

	It("Round-trips an FRotator through JSON in LeftUpForward display mode", [this]()
	{
		// Doesn't assert the exact intermediate LUF left/up/forward values -- that would mean
		// hand-deriving FQuat::ToLUFEuler's matrix decomposition, which is exactly the math this
		// test isn't trying to re-implement. Read(Write(x)) == x still catches the realistic bug:
		// a mismatched tuple order between the converter's to/from-LUF helpers.
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);

		FRotatorConverterTest TestIn;
		TestIn.TestRotator = FRotator(10.0, 20.0, 30.0);

		UStruct* Struct = FRotatorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestRotator");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestRotator);
		if (!TestTrue("Json", OutJson.IsValid())) return;
		TSharedPtr<FJsonObject> JsonObject = OutJson->AsObject();
		if (TestTrue("Json object", JsonObject.IsValid()))
		{
			TestTrue("Has left", JsonObject->HasField(TEXT("left")));
			TestTrue("Has up", JsonObject->HasField(TEXT("up")));
			TestTrue("Has forward", JsonObject->HasField(TEXT("forward")));
			TestFalse("No pitch key", JsonObject->HasField(TEXT("pitch")));
		}

		FRotatorConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestRotator));
		TestTrue("Round trip", TestOut.TestRotator.Equals(TestIn.TestRotator, UE_KINDA_SMALL_NUMBER));
	});

	It("Accepts raw pitch/yaw/roll input for an FRotator even in LeftUpForward display mode", [this]()
	{
		UStruct* Struct = FRotatorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestRotator");
		const FRotator Original(10.0, 20.0, 30.0);

		TSharedPtr<FJsonValue> RawJson;
		{
			UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);
			RawJson = PropertyToJsonData(Property, &Original);
		}

		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);
		FRotatorConverterTest TestOut;
		TestTrue("Parsed", JsonDataToProperty(RawJson, Property, &TestOut.TestRotator));
		// pitch/yaw/roll is treated as already-FRU: no conversion, unlike left/up/forward input.
		TestTrue("Raw passthrough", TestOut.TestRotator.Equals(Original, UE_KINDA_SMALL_NUMBER));
	});

	It("Accepts left/up/forward input for an FRotator even in FRU display mode", [this]()
	{
		UStruct* Struct = FRotatorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestRotator");
		const FRotator Original(10.0, 20.0, 30.0);

		TSharedPtr<FJsonValue> LUFJson;
		{
			UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
				EAxisList::LeftUpForward);
			LUFJson = PropertyToJsonData(Property, &Original);
		}

		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);
		FRotatorConverterTest TestOut;
		TestTrue("Parsed", JsonDataToProperty(LUFJson, Property, &TestOut.TestRotator));
		// left/up/forward is still converted even while displaying FRU, recovering the original.
		TestTrue("Converted to FRU", TestOut.TestRotator.Equals(Original, UE_KINDA_SMALL_NUMBER));
	});
}

#endif
