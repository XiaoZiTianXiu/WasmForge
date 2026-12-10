// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VectorConverterTest.h"

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"

#include "ScopedSpatialConverterAxisOverride.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/VectorConverter.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FToolsetVectorConverterSpec, "AIAssistant.ToolsetRegistry.VectorConverterSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetVectorConverterSpec)

void FToolsetVectorConverterSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

	It("Requires every axis of a provided vector when asked to, in FRU display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		FProperty* Property = FVectorConverterTest::StaticStruct()->FindPropertyByName("SpatialVector");
		const TSharedRef<FJsonObject> Partial = MakeShared<FJsonObject>();
		Partial->SetNumberField(TEXT("x"), 2.0);
		UE::ToolsetRegistry::FToolsetJsonImportContext Strict;
		Strict.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;

		FVectorConverterTest Value;
		Value.SpatialVector = FVector(7.0, 8.0, 9.0);
		FText FailReason;
		TestFalse("Rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(Partial), Property, &Value.SpatialVector, nullptr, nullptr, Strict.ImportFlags, &FailReason));
		TestTrue("Names the missing member", FailReason.ToString().Contains(TEXT("Missing JSON value named Y")));
		// An empty object is just as incomplete.
		FText EmptyFailReason;
		TestFalse("Empty rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), Property, &Value.SpatialVector, nullptr, nullptr, Strict.ImportFlags, &EmptyFailReason));
		TestTrue("Names the missing members", EmptyFailReason.ToString().Contains(TEXT("Missing JSON value named X")));

		// Without the flag the same input still merges into the existing value.
		Value.SpatialVector = FVector(7.0, 8.0, 9.0);
		TestTrue("Merged", JsonDataToProperty(
			MakeShared<FJsonValueObject>(Partial), Property, &Value.SpatialVector));
		TestEqual("Only X is overwritten", Value.SpatialVector, FVector(2.0, 8.0, 9.0));
	});

	It("Requires every axis of a provided vector when asked to, in LeftUpForward display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);

		FProperty* Property = FVectorConverterTest::StaticStruct()->FindPropertyByName("SpatialVector");
		const TSharedRef<FJsonObject> Partial = MakeShared<FJsonObject>();
		Partial->SetNumberField(TEXT("left"), 2.0);
		UE::ToolsetRegistry::FToolsetJsonImportContext Strict;
		Strict.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;

		FVectorConverterTest Value;
		FText FailReason;
		TestFalse("Rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(Partial), Property, &Value.SpatialVector, nullptr, nullptr, Strict.ImportFlags, &FailReason));
		TestTrue("Names the missing axes", FailReason.ToString().Contains(TEXT("missing: up, forward")));
		// An empty object is just as incomplete.
		FText EmptyFailReason;
		TestFalse("Empty rejected", JsonDataToProperty(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), Property, &Value.SpatialVector, nullptr, nullptr, Strict.ImportFlags, &EmptyFailReason));
		TestTrue("Names the missing members", EmptyFailReason.ToString().Contains(TEXT("missing: left, up, forward")));
	});

	It("Reports an unknown key beside left/up/forward keys instead of dropping it", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);

		FProperty* Property = FVectorConverterTest::StaticStruct()->FindPropertyByName("SpatialVector");
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("left"), 2.0);
		Json->SetNumberField(TEXT("upp"), 3.0);
		TArray<FJsonImportDiagnostic> Diagnostics;

		FVectorConverterTest Value;
		TestTrue("Imported", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, &Value.SpatialVector, nullptr, &Diagnostics));
		if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
		{
			TestEqual("Unmatched key", Diagnostics[0].JsonKey, FString(TEXT("upp")));
		}
	});

	It("Claims a meta=(Spatial) FVector property", [this]()
	{
		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("SpatialVector");

		UE::ToolsetRegistry::FToolsetVectorConverter Converter;
		TestTrue("Spatial vector claimed", Converter.CanConvertProperty(Property));
	});

	It("Claims a meta=(SpatialScale) FVector property", [this]()
	{
		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("SpatialScaleVector");

		UE::ToolsetRegistry::FToolsetVectorConverter Converter;
		TestTrue("Spatial scale vector claimed", Converter.CanConvertProperty(Property));
	});

	It("Does not claim a plain (untagged) FVector property", [this]()
	{
		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("PlainVector");

		UE::ToolsetRegistry::FToolsetVectorConverter Converter;
		TestFalse("Plain vector not claimed", Converter.CanConvertProperty(Property));
	});

	It("Vector schema differs between display modes only in axis names", [this]()
	{
		// Y/Z/X are left/up/forward. Everything else (optionality, defaults) must match.
		const TCHAR* AxisPairs[][2] = { { TEXT("y"), TEXT("left") }, { TEXT("z"), TEXT("up") }, { TEXT("x"), TEXT("forward") } };

		UStruct* Struct = FVectorConverterTest::StaticStruct();
		for (const TCHAR* PropertyName : { TEXT("SpatialVector"), TEXT("SpatialScaleVector") })
		{
			FProperty* Property = Struct->FindPropertyByName(PropertyName);

			TSharedPtr<FJsonObject> FRUSchema;
			{
				UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);
				FRUSchema = PropertyToJsonSchema(Property);
			}
			TSharedPtr<FJsonObject> LUFSchema;
			{
				UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);
				LUFSchema = PropertyToJsonSchema(Property);
			}
			if (!TestTrue(PropertyName, FRUSchema.IsValid() && LUFSchema.IsValid())) continue;

			const TSharedPtr<FJsonObject>* FRUProperties = nullptr;
			const TSharedPtr<FJsonObject>* LUFProperties = nullptr;
			if (!(FRUSchema->TryGetObjectField(TEXT("properties"), FRUProperties) &&
				LUFSchema->TryGetObjectField(TEXT("properties"), LUFProperties)))
			{
				AddError(FString::Printf(TEXT("%s schema has no properties"), PropertyName));
				continue;
			}
			TestEqual(*FString::Printf(TEXT("%s axis count"), PropertyName), (*LUFProperties)->Values.Num(), (*FRUProperties)->Values.Num());
			TestEqual(*FString::Printf(TEXT("%s has required"), PropertyName), LUFSchema->HasField(TEXT("required")), FRUSchema->HasField(TEXT("required")));
			for (const TSharedPtr<FJsonObject>& Schema : { FRUSchema, LUFSchema })
			{
				TArray<FString> RequiredAxes;
				Schema->TryGetStringArrayField(TEXT("required"), RequiredAxes);
				TestEqual(*FString::Printf(TEXT("%s requires every axis"), PropertyName), RequiredAxes.Num(), Schema->GetObjectField(TEXT("properties"))->Values.Num());
			}

			for (const TCHAR* const (&Pair)[2] : AxisPairs)
			{
				const TSharedPtr<FJsonObject>* FRUAxis = nullptr;
				const TSharedPtr<FJsonObject>* LUFAxis = nullptr;
				if (!(TestTrue(*FString::Printf(TEXT("%s.%s"), PropertyName, Pair[0]), (*FRUProperties)->TryGetObjectField(Pair[0], FRUAxis)) &&
					TestTrue(*FString::Printf(TEXT("%s.%s"), PropertyName, Pair[1]), (*LUFProperties)->TryGetObjectField(Pair[1], LUFAxis))))
				{
					continue;
				}
				double FRUDefault = 0.0, LUFDefault = 0.0;
				const bool bFRUHasDefault = (*FRUAxis)->TryGetNumberField(TEXT("default"), FRUDefault);
				const bool bLUFHasDefault = (*LUFAxis)->TryGetNumberField(TEXT("default"), LUFDefault);
				TestEqual(*FString::Printf(TEXT("%s.%s has default"), PropertyName, Pair[1]), bLUFHasDefault, bFRUHasDefault);
				// Equal as 0 is the same value in both spaces.
				TestEqual(*FString::Printf(TEXT("%s.%s default"), PropertyName, Pair[1]), LUFDefault, FRUDefault);
			}
		}
	});

	It("Claims an untagged FVector UFunction parameter", [this]()
	{
		UFunction* Function = UVectorConverterFunctionTest::StaticClass()->FindFunctionByName(
			"FunctionWithVectorParamAndReturn");
		FProperty* Property = Function->FindPropertyByName("Position");

		UE::ToolsetRegistry::FToolsetVectorConverter Converter;
		TestTrue("UFunction param claimed", Converter.CanConvertProperty(Property));
	});

	It("Preserves an untagged FVector UFunction parameter's own description in its schema", [this]()
	{
		UFunction* Function = UVectorConverterFunctionTest::StaticClass()->FindFunctionByName(
			"FunctionWithVectorParamAndReturn");
		FProperty* Property = Function->FindPropertyByName("Position");

		UE::ToolsetRegistry::FToolsetVectorConverter Converter;

		{
			UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);
			TSharedPtr<FJsonObject> Schema = Converter.PropertyToJsonSchema(Property);
			FString Description;
			TestTrue("FRU description present", Schema.IsValid() &&
				Schema->TryGetStringField(TEXT("description"), Description));
			TestEqual("FRU description", Description, FString(TEXT("World-space destination for testing.")));
		}
		{
			UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
				EAxisList::LeftUpForward);
			TSharedPtr<FJsonObject> Schema = Converter.PropertyToJsonSchema(Property);
			FString Description;
			TestTrue("LUF description present", Schema.IsValid() &&
				Schema->TryGetStringField(TEXT("description"), Description));
			TestEqual("LUF description", Description, FString(TEXT("World-space destination for testing.")));
		}
	});

	It("Claims an untagged FVector UFunction return value", [this]()
	{
		UFunction* Function = UVectorConverterFunctionTest::StaticClass()->FindFunctionByName(
			"FunctionWithVectorParamAndReturn");
		FProperty* Property = Function->FindPropertyByName("ReturnValue");

		UE::ToolsetRegistry::FToolsetVectorConverter Converter;
		TestTrue("UFunction return value claimed", Converter.CanConvertProperty(Property));
	});

	It("Round-trips a meta=(Spatial) FVector through JSON in FRU display mode (passthrough)", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		FVectorConverterTest TestIn;
		TestIn.SpatialVector = FVector(1.0, 2.0, 3.0);

		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("SpatialVector");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.SpatialVector);
		if (!TestTrue("Json", OutJson.IsValid())) return;
		TSharedPtr<FJsonObject> JsonObject = OutJson->AsObject();
		if (!TestTrue("Json object", JsonObject.IsValid())) return;

		double X = 0.0, Y = 0.0, Z = 0.0;
		JsonObject->TryGetNumberField(TEXT("x"), X);
		JsonObject->TryGetNumberField(TEXT("y"), Y);
		JsonObject->TryGetNumberField(TEXT("z"), Z);
		TestEqual("X unchanged", X, 1.0);
		TestEqual("Y unchanged", Y, 2.0);
		TestEqual("Z unchanged", Z, 3.0);

		FVectorConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.SpatialVector));
		TestEqual("Round trip", TestOut.SpatialVector, TestIn.SpatialVector);
	});

	It("Exports left/up/forward for a meta=(Spatial) FVector in LeftUpForward display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);

		FVectorConverterTest TestIn;
		TestIn.SpatialVector = FVector(1.0, 2.0, 3.0);

		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("SpatialVector");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.SpatialVector);
		if (!TestTrue("Json", OutJson.IsValid())) return;
		TSharedPtr<FJsonObject> JsonObject = OutJson->AsObject();
		if (!TestTrue("Json object", JsonObject.IsValid())) return;

		// X (Forward) and Z (Up) map straight across; Y (Right in engine terms) is negated to Left.
		double Left = 0.0, Up = 0.0, Forward = 0.0;
		TestTrue("Has left", JsonObject->TryGetNumberField(TEXT("left"), Left));
		TestTrue("Has up", JsonObject->TryGetNumberField(TEXT("up"), Up));
		TestTrue("Has forward", JsonObject->TryGetNumberField(TEXT("forward"), Forward));
		TestFalse("No x key", JsonObject->HasField(TEXT("x")));
		TestEqual("Left", Left, -2.0);
		TestEqual("Up", Up, 3.0);
		TestEqual("Forward", Forward, 1.0);

		FVectorConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.SpatialVector));
		TestEqual("Round trip", TestOut.SpatialVector, TestIn.SpatialVector);
	});

	It("Accepts raw x/y/z input for a meta=(Spatial) FVector even in LeftUpForward display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);

		TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		JsonObject->SetNumberField(TEXT("x"), 1.0);
		JsonObject->SetNumberField(TEXT("y"), 2.0);
		JsonObject->SetNumberField(TEXT("z"), 3.0);
		TSharedPtr<FJsonValue> InJson = MakeShared<FJsonValueObject>(JsonObject);

		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("SpatialVector");

		FVectorConverterTest TestOut;
		TestTrue("Parsed", JsonDataToProperty(InJson, Property, &TestOut.SpatialVector));
		// x/y/z is treated as already-FRU: no conversion, unlike left/up/forward input.
		TestEqual("Raw passthrough", TestOut.SpatialVector, FVector(1.0, 2.0, 3.0));
	});

	It("Accepts left/up/forward input for a meta=(Spatial) FVector even in FRU display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		JsonObject->SetNumberField(TEXT("left"), 2.0);
		JsonObject->SetNumberField(TEXT("up"), 3.0);
		JsonObject->SetNumberField(TEXT("forward"), 1.0);
		TSharedPtr<FJsonValue> InJson = MakeShared<FJsonValueObject>(JsonObject);

		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("SpatialVector");

		FVectorConverterTest TestOut;
		TestTrue("Parsed", JsonDataToProperty(InJson, Property, &TestOut.SpatialVector));
		TestEqual("Converted to FRU", TestOut.SpatialVector, FVector(1.0, -2.0, 3.0));
	});

	It("Relabels but does not negate a meta=(SpatialScale) FVector in LeftUpForward display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);

		FVectorConverterTest TestIn;
		TestIn.SpatialScaleVector = FVector(1.0, 2.0, 3.0);

		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("SpatialScaleVector");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.SpatialScaleVector);
		if (!TestTrue("Json", OutJson.IsValid())) return;
		TSharedPtr<FJsonObject> JsonObject = OutJson->AsObject();
		if (!TestTrue("Json object", JsonObject.IsValid())) return;

		double Left = 0.0, Up = 0.0, Forward = 0.0;
		TestTrue("Has left", JsonObject->TryGetNumberField(TEXT("left"), Left));
		TestTrue("Has up", JsonObject->TryGetNumberField(TEXT("up"), Up));
		TestTrue("Has forward", JsonObject->TryGetNumberField(TEXT("forward"), Forward));
		TestEqual("Left (Y) not negated", Left, 2.0);
		TestEqual("Up", Up, 3.0);
		TestEqual("Forward", Forward, 1.0);

		FVectorConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.SpatialScaleVector));
		TestEqual("Round trip", TestOut.SpatialScaleVector, TestIn.SpatialScaleVector);
	});

	It("Does not negate an untagged (non-Spatial) FVector even in LeftUpForward display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);

		FVectorConverterTest TestIn;
		TestIn.PlainVector = FVector(1.0, 2.0, 3.0);

		UStruct* Struct = FVectorConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("PlainVector");

		// No registered converter claims this property, so it goes through the default
		// reflection-based pipeline untouched regardless of display mode.
		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.PlainVector);
		if (!TestTrue("Json", OutJson.IsValid())) return;
		TSharedPtr<FJsonObject> JsonObject = OutJson->AsObject();
		if (!TestTrue("Json object", JsonObject.IsValid())) return;

		double Y = 0.0;
		JsonObject->TryGetNumberField(TEXT("y"), Y);
		TestEqual("Y unchanged", Y, 2.0);
	});
}

#endif
