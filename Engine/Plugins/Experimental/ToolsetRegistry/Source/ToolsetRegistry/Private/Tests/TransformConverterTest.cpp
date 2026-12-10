// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TransformConverterTest.h"

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"

#include "ScopedSpatialConverterAxisOverride.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/TransformConverter.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FToolsetTransformConverterSpec, "AIAssistant.ToolsetRegistry.TransformConverterSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	void TestTransformSchema(const TSharedPtr<FJsonObject>& Schema);
	void TestIdentityAxisDefaults(EAxisList::Type DisplayMode, const TArray<FString>& AxisNames);
END_DEFINE_SPEC(FToolsetTransformConverterSpec)

void FToolsetTransformConverterSpec::TestTransformSchema(const TSharedPtr<FJsonObject>& Schema)
{
	if (!TestTrue("Schema", Schema.IsValid())) return;

	FString Type;
	TestTrue("Type", Schema->TryGetStringField(TEXT("type"), Type));
	TestEqual("Type", Type, FString(TEXT("object")));

	TestFalse("No required", Schema->HasField(TEXT("required")));

	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!(TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties)) &&
		Properties))
	{
		return;
	}
	for (const FString& Field : TArray<FString>{ TEXT("translation"), TEXT("rotation"), TEXT("scale3D") })
	{
		const TSharedPtr<FJsonObject>* SubSchema = nullptr;
		TestTrue(*Field, Properties->Get()->TryGetObjectField(Field, SubSchema));
	}
}

// The schema advertises the default transform's value per axis (translation 0, rotation 0, scale 1; not
// FVector's generic 0, which would be wrong for scale), and every axis is required, since a provided
// vector or rotator must be complete. Only the axis names may differ between display modes.
void FToolsetTransformConverterSpec::TestIdentityAxisDefaults(
	EAxisList::Type DisplayMode, const TArray<FString>& AxisNames)
{
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;
	UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(DisplayMode);

	UStruct* Struct = FTransformConverterTest::StaticStruct();
	FProperty* Property = Struct->FindPropertyByName("TestTransform");
	const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Property);
	if (!TestTrue("Schema", Schema.IsValid())) return;

	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!(TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties)) && Properties))
	{
		return;
	}

	const TPair<FString, double> Expected[] = { { TEXT("translation"), 0.0 }, { TEXT("rotation"), 0.0 }, { TEXT("scale3D"), 1.0 } };
	for (const TPair<FString, double>& ExpectedField : Expected)
	{
		const FString& Field = ExpectedField.Key;
		const TSharedPtr<FJsonObject>* FieldSchema = nullptr;
		const TSharedPtr<FJsonObject>* AxisProperties = nullptr;
		if (!(TestTrue(*Field, (*Properties)->TryGetObjectField(Field, FieldSchema)) && FieldSchema))
		{
			continue;
		}
		TestFalse(*(Field + TEXT(" has no default")), (*FieldSchema)->HasField(TEXT("default")));
		if (!(TestTrue(*(Field + TEXT(" properties")), (*FieldSchema)->TryGetObjectField(TEXT("properties"), AxisProperties)) && AxisProperties))
		{
			continue;
		}
		// Rotation's axes are pitch/yaw/roll in FRU mode.
		const bool bIsRotationInFRU = Field == TEXT("rotation") && AxisNames[0] == TEXT("x");
		const TArray<FString> Axes = bIsRotationInFRU ? TArray<FString>{ TEXT("pitch"), TEXT("yaw"), TEXT("roll") } : AxisNames;
		TestEqual(*(Field + TEXT(" axis count")), (*AxisProperties)->Values.Num(), Axes.Num());

		// A vector or rotator given for a parameter must be complete, so every axis is required.
		TArray<FString> RequiredAxes;
		(*FieldSchema)->TryGetStringArrayField(TEXT("required"), RequiredAxes);
		TArray<FString> ExpectedAxes = Axes;
		RequiredAxes.Sort();
		ExpectedAxes.Sort();
		TestTrue(*(Field + TEXT(" required axes")), RequiredAxes == ExpectedAxes);
		for (const FString& Axis : Axes)
		{
			const TSharedPtr<FJsonObject>* AxisSchema = nullptr;
			if (TestTrue(*(Field + TEXT(".") + Axis), (*AxisProperties)->TryGetObjectField(Axis, AxisSchema)) && AxisSchema)
			{
				double Default = -1.0;
				TestTrue(*(Field + TEXT(".") + Axis + TEXT(" has a default")), (*AxisSchema)->TryGetNumberField(TEXT("default"), Default));
				TestEqual(*(Field + TEXT(".") + Axis + TEXT(" default")), Default, ExpectedField.Value);
				TestFalse(*(Field + TEXT(".") + Axis + TEXT(" default isn't negative zero")), FMath::IsNegativeOrNegativeZero(Default));
			}
		}
	}
}

void FToolsetTransformConverterSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

	It("Converts FTransform property to transform schema", [this]()
	{
		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName("TestTransform");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestTransformSchema(Schema);
	});

	It("Transform schema advertises identity defaults per axis in FRU display mode", [this]()
	{
		TestIdentityAxisDefaults(EAxisList::XYZ, { TEXT("x"), TEXT("y"), TEXT("z") });
	});

	It("Transform schema advertises identity defaults per axis in LeftUpForward display mode", [this]()
	{
		TestIdentityAxisDefaults(EAxisList::LeftUpForward, { TEXT("left"), TEXT("up"), TEXT("forward") });
	});

	It("Partial left/up/forward vector in an FTransform field keeps the omitted axes", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);

		FTransformConverterTest Test;
		Test.TestTransform = FTransform(FQuat::Identity, FVector(10.0, 20.0, 30.0), FVector(1.5, 2.5, 3.5));

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		TSharedPtr<FJsonObject> LocationJson = MakeShared<FJsonObject>();
		LocationJson->SetNumberField(TEXT("up"), 500.0);
		TSharedPtr<FJsonObject> ScaleJson = MakeShared<FJsonObject>();
		ScaleJson->SetNumberField(TEXT("left"), 9.0);
		TSharedPtr<FJsonObject> PartialJson = MakeShared<FJsonObject>();
		PartialJson->SetObjectField(TEXT("translation"), LocationJson);
		PartialJson->SetObjectField(TEXT("scale3D"), ScaleJson);

		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(PartialJson), Property, &Test.TestTransform));
		TestEqual("Location only up (Z) overridden", Test.TestTransform.GetTranslation(), FVector(10.0, 20.0, 500.0));
		// Scale's left is Y unchanged, not negated.
		TestEqual("Scale only left (Y) overridden", Test.TestTransform.GetScale3D(), FVector(1.5, 9.0, 3.5));
	});

	It("Partial left/up/forward rotator in an FTransform field keeps the omitted axes", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		FTransformConverterTest Test;
		Test.TestTransform = FTransform(FRotator(15.0, 45.0, 10.0).Quaternion());

		// Read the base rotation's own LUF values rather than hand-deriving them.
		const TSharedPtr<FJsonValue> BaseJson = PropertyToJsonData(Property, &Test.TestTransform);
		const TSharedPtr<FJsonObject>* BaseRotation = nullptr;
		if (!BaseJson.IsValid() || !BaseJson->AsObject()->TryGetObjectField(TEXT("rotation"), BaseRotation) || !BaseRotation)
		{
			AddError("Base json has no rotation");
			return;
		}
		double BaseLeft = 0.0, BaseUp = 0.0, BaseForward = 0.0;
		(*BaseRotation)->TryGetNumberField(TEXT("left"), BaseLeft);
		(*BaseRotation)->TryGetNumberField(TEXT("up"), BaseUp);
		(*BaseRotation)->TryGetNumberField(TEXT("forward"), BaseForward);

		TSharedPtr<FJsonObject> RotationJson = MakeShared<FJsonObject>();
		RotationJson->SetNumberField(TEXT("up"), BaseUp + 10.0);
		TSharedPtr<FJsonObject> PartialJson = MakeShared<FJsonObject>();
		PartialJson->SetObjectField(TEXT("rotation"), RotationJson);
		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(PartialJson), Property, &Test.TestTransform));

		const TSharedPtr<FJsonValue> ResultJson = PropertyToJsonData(Property, &Test.TestTransform);
		const TSharedPtr<FJsonObject>* ResultRotation = nullptr;
		if (!ResultJson.IsValid() || !ResultJson->AsObject()->TryGetObjectField(TEXT("rotation"), ResultRotation) || !ResultRotation)
		{
			AddError("Result json has no rotation");
			return;
		}
		double Left = 0.0, Up = 0.0, Forward = 0.0;
		(*ResultRotation)->TryGetNumberField(TEXT("left"), Left);
		(*ResultRotation)->TryGetNumberField(TEXT("up"), Up);
		(*ResultRotation)->TryGetNumberField(TEXT("forward"), Forward);
		TestTrue("Left preserved", FMath::IsNearlyEqual(Left, BaseLeft, UE_KINDA_SMALL_NUMBER));
		TestTrue("Up overridden", FMath::IsNearlyEqual(Up, BaseUp + 10.0, UE_KINDA_SMALL_NUMBER));
		TestTrue("Forward preserved", FMath::IsNearlyEqual(Forward, BaseForward, UE_KINDA_SMALL_NUMBER));
	});

	It("Round-trips an FTransform through JSON in FRU display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		FTransformConverterTest TestIn;
		TestIn.TestTransform = FTransform(
			FRotator(10.f, 20.f, 30.f).Quaternion(),
			FVector(100.f, 200.f, 300.f),
			FVector(2.f, 3.f, 4.f));

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestTransform);
		if (!TestTrue("Json", OutJson.IsValid())) return;

		TSharedPtr<FJsonObject> JsonObject = OutJson->AsObject();
		if (!TestTrue("Json object", JsonObject.IsValid())) return;

		TestTrue("location", JsonObject->HasField(TEXT("translation")));
		TestTrue("rotation", JsonObject->HasField(TEXT("rotation")));
		TestTrue("scale", JsonObject->HasField(TEXT("scale3D")));

		FTransformConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestTransform));
		TestEqual("Location", TestOut.TestTransform.GetTranslation(),
			TestIn.TestTransform.GetTranslation());
		TestEqual("Rotation", TestOut.TestTransform.GetRotation().Rotator(),
			TestIn.TestTransform.GetRotation().Rotator());
		TestEqual("Scale", TestOut.TestTransform.GetScale3D(),
			TestIn.TestTransform.GetScale3D());
	});

	It("Round-trips an FTransform through JSON in LeftUpForward display mode", [this]()
	{
		// Checks Scale's JSON value directly, not just that it round-trips: a passthrough bug could
		// otherwise still accidentally round-trip this symmetric input.
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);

		FTransformConverterTest TestIn;
		TestIn.TestTransform = FTransform(
			FRotator(10.f, 20.f, 30.f).Quaternion(),
			FVector(100.f, 200.f, 300.f),
			FVector(2.f, 3.f, 4.f));

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestTransform);
		if (!TestTrue("Json", OutJson.IsValid())) return;
		TSharedPtr<FJsonObject> JsonObject = OutJson->AsObject();
		if (!TestTrue("Json object", JsonObject.IsValid())) return;

		const TSharedPtr<FJsonObject>* ScaleJson = nullptr;
		if (TestTrue("scale", JsonObject->TryGetObjectField(TEXT("scale3D"), ScaleJson)) && ScaleJson)
		{
			// Scale's fields relabel the same as Location's (left/up/forward), but the values are
			// never negated: Left is Y unchanged, not -Y.
			double Left = 0.0, Up = 0.0, Forward = 0.0;
			(*ScaleJson)->TryGetNumberField(TEXT("left"), Left);
			(*ScaleJson)->TryGetNumberField(TEXT("up"), Up);
			(*ScaleJson)->TryGetNumberField(TEXT("forward"), Forward);
			TestFalse("scale has no x", (*ScaleJson)->HasField(TEXT("x")));
			TestEqual("Scale left (Y) not negated", Left, 3.0);
			TestEqual("Scale up (Z)", Up, 4.0);
			TestEqual("Scale forward (X)", Forward, 2.0);
		}

		const TSharedPtr<FJsonObject>* LocationJson = nullptr;
		if (TestTrue("location", JsonObject->TryGetObjectField(TEXT("translation"), LocationJson)) && LocationJson)
		{
			TestTrue("location.left", (*LocationJson)->HasField(TEXT("left")));
			TestFalse("location has no x", (*LocationJson)->HasField(TEXT("x")));
		}
		const TSharedPtr<FJsonObject>* RotationJson = nullptr;
		if (TestTrue("rotation", JsonObject->TryGetObjectField(TEXT("rotation"), RotationJson)) && RotationJson)
		{
			TestTrue("rotation.left", (*RotationJson)->HasField(TEXT("left")));
			TestFalse("rotation has no pitch", (*RotationJson)->HasField(TEXT("pitch")));
		}

		FTransformConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestTransform));
		TestTrue("Location round trip", TestOut.TestTransform.GetTranslation().Equals(
			TestIn.TestTransform.GetTranslation(), UE_KINDA_SMALL_NUMBER));
		TestTrue("Rotation round trip", TestOut.TestTransform.GetRotation().Rotator().Equals(
			TestIn.TestTransform.GetRotation().Rotator(), UE_KINDA_SMALL_NUMBER));
		TestEqual("Scale round trip", TestOut.TestTransform.GetScale3D(),
			TestIn.TestTransform.GetScale3D());
	});

	It("Partial FTransform JSON preserves unset fields", [this]()
	{
		// Verify JsonDataToProperty with a partial JSON object (only location) leaves
		// the existing rotation and scale unchanged — matching to_ue semantics.
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		const FRotator OriginalRotation(45.f, 90.f, 0.f);
		const FVector OriginalScale(2.f, 2.f, 2.f);

		FTransformConverterTest Test;
		Test.TestTransform = FTransform(
			OriginalRotation.Quaternion(), FVector::ZeroVector, OriginalScale);

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		const FVector NewLocation(1.f, 2.f, 3.f);
		TSharedPtr<FJsonObject> LocationJson = MakeShared<FJsonObject>();
		LocationJson->SetNumberField(TEXT("x"), NewLocation.X);
		LocationJson->SetNumberField(TEXT("y"), NewLocation.Y);
		LocationJson->SetNumberField(TEXT("z"), NewLocation.Z);

		TSharedPtr<FJsonObject> PartialJson = MakeShared<FJsonObject>();
		PartialJson->SetObjectField(TEXT("translation"), LocationJson);

		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(PartialJson), Property, &Test.TestTransform));
		TestEqual("Location updated", Test.TestTransform.GetTranslation(), NewLocation);
		TestEqual("Rotation preserved", Test.TestTransform.GetRotation().Rotator(), OriginalRotation);
		TestEqual("Scale preserved", Test.TestTransform.GetScale3D(), OriginalScale);
	});

	It("Partial vector in an FTransform field keeps the omitted axes", [this]()
	{
		// scale {x: 2} must only override X; Y and Z keep the existing values rather than becoming 0.
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		const FVector OriginalLocation(10.f, 20.f, 30.f);
		const FVector OriginalScale(1.5f, 2.5f, 3.5f);

		FTransformConverterTest Test;
		Test.TestTransform = FTransform(FQuat::Identity, OriginalLocation, OriginalScale);

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		TSharedPtr<FJsonObject> ScaleJson = MakeShared<FJsonObject>();
		ScaleJson->SetNumberField(TEXT("x"), 2.0);
		TSharedPtr<FJsonObject> LocationJson = MakeShared<FJsonObject>();
		LocationJson->SetNumberField(TEXT("z"), 500.0);

		TSharedPtr<FJsonObject> PartialJson = MakeShared<FJsonObject>();
		PartialJson->SetObjectField(TEXT("scale3D"), ScaleJson);
		PartialJson->SetObjectField(TEXT("translation"), LocationJson);

		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(PartialJson), Property, &Test.TestTransform));
		TestEqual("Scale only X overridden", Test.TestTransform.GetScale3D(), FVector(2.0, 2.5, 3.5));
		TestEqual("Location only Z overridden", Test.TestTransform.GetTranslation(), FVector(10.0, 20.0, 500.0));
	});

	It("Partial rotator in an FTransform field keeps the omitted axes", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		const FRotator OriginalRotation(15.f, 45.f, 10.f);

		FTransformConverterTest Test;
		Test.TestTransform = FTransform(OriginalRotation.Quaternion());

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		TSharedPtr<FJsonObject> RotationJson = MakeShared<FJsonObject>();
		RotationJson->SetNumberField(TEXT("yaw"), 60.0);
		TSharedPtr<FJsonObject> PartialJson = MakeShared<FJsonObject>();
		PartialJson->SetObjectField(TEXT("rotation"), RotationJson);

		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(PartialJson), Property, &Test.TestTransform));
		const FRotator Result = Test.TestTransform.GetRotation().Rotator();
		TestTrue("Only yaw overridden", Result.Equals(FRotator(15.0, 60.0, 10.0), UE_KINDA_SMALL_NUMBER));
	});

	It("Requires every axis of a provided vector inside an FTransform when asked to, but not every field", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

		FProperty* Property = FTransformConverterTest::StaticStruct()->FindPropertyByName("TestTransform");
		UE::ToolsetRegistry::FToolsetJsonImportContext Strict;
		Strict.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;
		UE::ToolsetRegistry::FToolsetTransformConverter Converter;

		FTransformConverterTest Value;
		Value.TestTransform = FTransform(FRotator(15.0, 45.0, 10.0).Quaternion(), FVector(10.0, 20.0, 30.0), FVector(1.5, 2.5, 3.5));

		// A provided scale must be complete.
		const TSharedRef<FJsonObject> PartialScale = MakeShared<FJsonObject>();
		PartialScale->SetNumberField(TEXT("x"), 2.0);
		const TSharedRef<FJsonObject> PartialScaleTransform = MakeShared<FJsonObject>();
		PartialScaleTransform->SetObjectField(TEXT("scale3D"), PartialScale);
		const UE::ToolsetRegistry::FToolsetJsonImportResult PartialScaleResult = Converter.JsonDataToProperty(
			MakeShared<FJsonValueObject>(PartialScaleTransform), Property, &Value.TestTransform, Strict);
		TestTrue("Partial scale rejected",
			PartialScaleResult.Outcome == UE::ToolsetRegistry::EToolsetJsonImportOutcome::Rejected);
		TestTrue("Names the missing member", PartialScaleResult.Reason.Contains(TEXT("Missing JSON value named Y")));
		TestEqual("Scale untouched", Value.TestTransform.GetScale3D(), FVector(1.5, 2.5, 3.5));

		// A field that isn't an object is rejected with a reason naming it.
		const TSharedRef<FJsonObject> NumberScaleTransform = MakeShared<FJsonObject>();
		NumberScaleTransform->SetNumberField(TEXT("scale3D"), 2.0);
		const UE::ToolsetRegistry::FToolsetJsonImportResult NumberScaleResult = Converter.JsonDataToProperty(
			MakeShared<FJsonValueObject>(NumberScaleTransform), Property, &Value.TestTransform, Strict);
		TestTrue("Non-object scale rejected",
			NumberScaleResult.Outcome == UE::ToolsetRegistry::EToolsetJsonImportOutcome::Rejected);
		TestTrue("Names the field", NumberScaleResult.Reason.Contains(TEXT("'scale3D' is not a JSON object")));

		// But omitting whole fields is fine: they keep the slot's value.
		Value.TestTransform = FTransform(FRotator(15.0, 45.0, 10.0).Quaternion(), FVector(10.0, 20.0, 30.0), FVector(1.5, 2.5, 3.5));
		const TSharedRef<FJsonObject> Location = MakeShared<FJsonObject>();
		Location->SetNumberField(TEXT("x"), 1.0);
		Location->SetNumberField(TEXT("y"), 2.0);
		Location->SetNumberField(TEXT("z"), 3.0);
		const TSharedRef<FJsonObject> LocationOnly = MakeShared<FJsonObject>();
		LocationOnly->SetObjectField(TEXT("translation"), Location);
		TestTrue("Location-only accepted", Converter.JsonDataToProperty(
			MakeShared<FJsonValueObject>(LocationOnly), Property, &Value.TestTransform, Strict).Outcome
			== UE::ToolsetRegistry::EToolsetJsonImportOutcome::Imported);
		TestEqual("Location set", Value.TestTransform.GetTranslation(), FVector(1.0, 2.0, 3.0));
		TestEqual("Scale kept", Value.TestTransform.GetScale3D(), FVector(1.5, 2.5, 3.5));
	});

	It("Accepts x/y/z location input for an FTransform even in LeftUpForward display mode", [this]()
	{
		UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride Override(
			EAxisList::LeftUpForward);

		TSharedPtr<FJsonObject> LocationJson = MakeShared<FJsonObject>();
		LocationJson->SetNumberField(TEXT("x"), 1.0);
		LocationJson->SetNumberField(TEXT("y"), 2.0);
		LocationJson->SetNumberField(TEXT("z"), 3.0);
		TSharedPtr<FJsonObject> TransformJson = MakeShared<FJsonObject>();
		TransformJson->SetObjectField(TEXT("translation"), LocationJson);

		UStruct* Struct = FTransformConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestTransform");

		FTransformConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(TransformJson), Property, &TestOut.TestTransform));
		// x/y/z is treated as already-FRU even while displaying LUF.
		TestEqual("Location raw passthrough", TestOut.TestTransform.GetTranslation(), FVector(1.0, 2.0, 3.0));
	});
}

#endif
