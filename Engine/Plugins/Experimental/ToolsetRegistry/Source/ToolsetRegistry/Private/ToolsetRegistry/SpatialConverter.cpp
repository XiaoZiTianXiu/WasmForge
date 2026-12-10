// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SpatialConverter.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/IConsoleManager.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "Math/Quat.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AxisDisplayInfo.h"
#include "UObject/PropertyOptional.h"

namespace
{
	// Off by default: LUF spatial conversion is experimental and this is the kill switch to disable
	// it in the field without a rebuild if it needs to come back out after landing.
	TAutoConsoleVariable<bool> CVarEnableLUFSpatialConversion(
		TEXT("ToolsetRegistry.EnableLUFSpatialConversion"),
		false,
		TEXT("Experimental. When true, and the editor's axis display convention is set to LUF ")
		TEXT("(Left-Up-Forward), tool-call spatial values (vectors, rotators, transforms) convert ")
		TEXT("to/from LUF at the JSON boundary. The LUF model instructions sent to the AI Assistant and ")
		TEXT("to MCP clients tell the model whether this conversion is on. execute_python's luf namespace ")
		TEXT("keys off the editor's axis display mode directly."),
		ECVF_Default);

	// ToLUFEuler() derives its result from a quaternion and commonly leaves near-zero denormals;
	// clamp them so a value that's conceptually 0 doesn't round-trip through JSON as e.g. 1e-14.
	// (No shared engine utility does this: ComponentTransformDetails, SplinePointDetails,
	// SGraphPinVector, and the Verse struct customizations each re-derive the same clamp locally.)
	FVector SanitizeNearZero(const FVector& InVector)
	{
		auto Clamp = [](double Value) { return FMath::IsNearlyZero(Value) ? 0.0 : Value; };
		return FVector(Clamp(InVector.X), Clamp(InVector.Y), Clamp(InVector.Z));
	}

	double SanitizeNearZero(double Value)
	{
		return FMath::IsNearlyZero(Value) ? 0.0 : Value;
	}

	// Engine.X = Forward, Engine.Y = Right, Engine.Z = Up. LUF relabels Right as Left, the same
	// physical axis pointing the opposite way, so this is a negation on top of the slot each
	// labeled component always occupies (see VerseLiteralClipboard::MakeEngineVectorFromLUF).
	// bIsScale skips the negation: a scale isn't directional, so Left is just Y unchanged.
	FVector VectorFromLUFComponents(double Left, double Up, double Forward, bool bIsScale)
	{
		const double EngineY = bIsScale ? Left : SanitizeNearZero(-Left);
		return FVector(Forward, EngineY, Up);
	}

	void VectorToLUFComponents(
		const FVector& EngineVector, double& OutLeft, double& OutUp, double& OutForward, bool bIsScale)
	{
		OutLeft = bIsScale ? EngineVector.Y : SanitizeNearZero(-EngineVector.Y);
		OutUp = EngineVector.Z;
		OutForward = EngineVector.X;
	}

	// Pitch/Yaw/Roll are read/written as LUF Left/Up/Forward degrees respectively, matching the
	// convention used by the Left/Up/Forward rotation widgets in the Details panel.
	FRotator RotatorFromLUFDegrees(double LeftDeg, double UpDeg, double ForwardDeg)
	{
		const FVector EulerRadsLUF = FMath::DegreesToRadians(FVector(LeftDeg, UpDeg, ForwardDeg));
		const FQuat Quat = FQuat::MakeFromLUFEuler(
			TTuple<FQuat::FReal, FQuat::FReal, FQuat::FReal>(EulerRadsLUF.X, EulerRadsLUF.Y, EulerRadsLUF.Z))
			.GetNormalized();
		return Quat.Rotator();
	}

	void RotatorToLUFDegrees(
		const FRotator& EngineRotator, double& OutLeftDeg, double& OutUpDeg, double& OutForwardDeg)
	{
		const FQuat Quat = EngineRotator.Quaternion().GetNormalized();
		const TTuple<FQuat::FReal, FQuat::FReal, FQuat::FReal> EulerRadsLUF = Quat.ToLUFEuler();
		const FVector EulerDegLUF = FMath::RadiansToDegrees(SanitizeNearZero(
			FVector(EulerRadsLUF.Get<0>(), EulerRadsLUF.Get<1>(), EulerRadsLUF.Get<2>())));
		OutLeftDeg = EulerDegLUF.X;
		OutUpDeg = EulerDegLUF.Y;
		OutForwardDeg = EulerDegLUF.Z;
	}

	// Shared shape for both Vector's and Rotator's LUF-mode JSON: three number fields, each defaulting
	// to 0 like the x/y/z and pitch/yaw/roll schemas the generic generator produces.
	TSharedPtr<FJsonObject> BuildLeftUpForwardSchema()
	{
		TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("object"));
		TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();
		for (const TCHAR* FieldName : { TEXT("left"), TEXT("up"), TEXT("forward") })
		{
			TSharedPtr<FJsonObject> NumberSchema = MakeShared<FJsonObject>();
			NumberSchema->SetStringField(TEXT("type"), TEXT("number"));
			NumberSchema->SetNumberField(TEXT("default"), 0.0);
			Properties->SetObjectField(FieldName, NumberSchema);
		}
		Schema->SetObjectField(TEXT("properties"), Properties);
		return Schema;
	}

	// A plain filter (no CustomCb) avoids recursing back into the registry's converters, while still
	// picking up the property's own description (same pattern as
	// FToolsetEnumConverter::PropertyToJsonSchema). "default" is each converter's own separate
	// responsibility via PropertyToDefault, so strip whatever this pass happened to collect.
	TSharedPtr<FJsonObject> PlainPropertySchema(TNotNull<const FProperty*> Property)
	{
		FJsonSchemaPropertyFilter PlainFilter;
		TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Property, PlainFilter);
		if (Schema.IsValid())
		{
			Schema->RemoveField(TEXT("default"));
		}
		return Schema;
	}

	// Removes "default" from every member below Schema, at any depth. Schema's own default is kept.
	void RemoveNestedDefaults(const TSharedPtr<FJsonObject>& Schema)
	{
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!Schema.IsValid() || !Schema->TryGetObjectField(TEXT("properties"), Properties))
		{
			return;
		}
		for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Member : (*Properties)->Values)
		{
			const TSharedPtr<FJsonObject>* MemberSchema = nullptr;
			if (Member.Value.IsValid() && Member.Value->TryGetObject(MemberSchema) && MemberSchema)
			{
				(*MemberSchema)->RemoveField(TEXT("default"));
				RemoveNestedDefaults(*MemberSchema);
			}
		}
	}

	// The value of an optional has no value of its own, so the optional's schema stops at its default
	// (null) and nothing inside it advertises one. Matches what the generator does for the members of an
	// unset optional, which it can't do here because this converter builds the value's schema itself.
	TSharedPtr<FJsonObject> StopAtOptionalDefault(TNotNull<const FProperty*> Property, TSharedPtr<FJsonObject> Schema)
	{
		if (Property->GetOwner<FOptionalProperty>())
		{
			RemoveNestedDefaults(Schema);
		}
		return Schema;
	}

	// Lists every member of Schema as required. A vector or rotator is rejected when imported for a
	// function parameter unless complete, so its schema says so. Done here, rather than by the schema
	// generator's strict-for-immutable-structs option, because this converter builds its own schemas.
	TSharedPtr<FJsonObject> RequireAllMembers(TSharedPtr<FJsonObject> Schema)
	{
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (Schema.IsValid() && Schema->TryGetObjectField(TEXT("properties"), Properties))
		{
			TArray<TSharedPtr<FJsonValue>> Required;
			for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Member : (*Properties)->Values)
			{
				Required.Add(MakeShared<FJsonValueString>(FString(Member.Key.ToView())));
			}
			Schema->SetArrayField(TEXT("required"), Required);
		}
		return Schema;
	}
}

namespace UE::ToolsetRegistry
{
	TOptional<EAxisList::Type> FSpatialConverter::TestOverrideCoordinateSystem;
	TOptional<bool> FSpatialConverter::TestOverrideSpatialConversionEnabled;

	void FSpatialConverter::GatherInstructions(TArray<FString>& OutInstructions)
	{
		if (!IsLUFAxisDisplay())
		{
			return;
		}
		if (IsLUFSpatialConversionEnabled())
		{
			OutInstructions.Add(TEXT(
				"The editor is in LUF (Left-Up-Forward, the Verse/UEFN coordinate convention) mode. "
				"Describe and expect positions and rotations in LUF terms, matching what the user "
				"sees -- tool calls already handle the conversion to and from the engine's native "
				"coordinates."));
		}
		else
		{
			OutInstructions.Add(TEXT(
				"The editor is displaying positions and rotations to the user in LUF (Left-Up-Forward, "
				"the Verse/UEFN coordinate convention), but tool calls do not convert: they still take "
				"and return the engine's native XYZ (Forward-Right-Up) coordinates directly, so "
				"translate to/from LUF yourself when describing them to the user."));
		}
	}

	bool FSpatialConverter::IsLUFSpatialConversionActive()
	{
		return IsLUFSpatialConversionEnabled() && IsLUFAxisDisplay();
	}

	bool FSpatialConverter::IsLUFAxisDisplay()
	{
		const EAxisList::Type CoordinateSystem = TestOverrideCoordinateSystem.IsSet()
			? TestOverrideCoordinateSystem.GetValue()
			: AxisDisplayInfo::GetAxisDisplayCoordinateSystem();
		return CoordinateSystem == EAxisList::LeftUpForward;
	}

	bool FSpatialConverter::IsLUFSpatialConversionEnabled()
	{
		return TestOverrideSpatialConversionEnabled.IsSet()
			? TestOverrideSpatialConversionEnabled.GetValue()
			: CVarEnableLUFSpatialConversion.GetValueOnAnyThread();
	}


	TSharedPtr<FJsonObject> FSpatialConverter::VectorJsonSchema()
	{
		return RequireAllMembers(IsLUFSpatialConversionActive()
			? BuildLeftUpForwardSchema()
			: ToolsetStructToJsonSchema(TBaseStructure<FVector>::Get()));
	}

	TSharedPtr<FJsonObject> FSpatialConverter::VectorJsonSchema(TNotNull<const FProperty*> Property)
	{
		if (!IsLUFSpatialConversionActive())
		{
			return RequireAllMembers(StopAtOptionalDefault(Property, PlainPropertySchema(Property)));
		}
		TSharedPtr<FJsonObject> Schema = BuildLeftUpForwardSchema();
		ApplyPropertyDescription(Schema, Property);
		return RequireAllMembers(StopAtOptionalDefault(Property, Schema));
	}

	TSharedPtr<FJsonValue> FSpatialConverter::VectorToJson(const FVector& EngineVector, bool bIsScale)
	{
		if (!IsLUFSpatialConversionActive())
		{
			return MakeShared<FJsonValueObject>(
				ToolsetStructToJsonData(TBaseStructure<FVector>::Get(), &EngineVector));
		}
		double Left = 0.0, Up = 0.0, Forward = 0.0;
		VectorToLUFComponents(EngineVector, Left, Up, Forward, bIsScale);
		TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("left"), Left);
		Object->SetNumberField(TEXT("up"), Up);
		Object->SetNumberField(TEXT("forward"), Forward);
		return MakeShared<FJsonValueObject>(Object);
	}

	FToolsetJsonImportResult FSpatialConverter::ImportLeftUpForwardVector(
		const TSharedPtr<FJsonObject>& JsonObject, FVector& InOutVector, bool bIsScale,
		TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags)
	{
		const bool bStrict = EnumHasAnyFlags(ImportFlags, EJsonObjectImportFlags::StrictForImmutableStructs);

		// Omitted axes keep InOutVector's current value, same as omitted x/y/z do.
		double Left = 0.0, Up = 0.0, Forward = 0.0;
		VectorToLUFComponents(InOutVector, Left, Up, Forward, bIsScale);

		const TCHAR* Names[] = { TEXT("left"), TEXT("up"), TEXT("forward") };
		double* Values[] = { &Left, &Up, &Forward };
		TArray<FString> Missing;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
		{
			if (!JsonObject->HasField(Names[Index]))
			{
				Missing.Add(Names[Index]);
			}
			else if (!JsonObject->TryGetNumberField(Names[Index], *Values[Index]))
			{
				return FToolsetJsonImportResult::Unhandled();
			}
		}

		// An empty object names no axes, so it only counts as left/up/forward when that is the display mode.
		const bool bAnyPresent = Missing.Num() < UE_ARRAY_COUNT(Names);
		const bool bEmptyInLeftUpForward = JsonObject->Values.IsEmpty() && IsLUFSpatialConversionActive();
		if (bStrict && !Missing.IsEmpty() && (bAnyPresent || bEmptyInLeftUpForward))
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("A vector needs all of left, up and forward, but is missing: %s."), *FString::Join(Missing, TEXT(", "))));
		}
		if (bAnyPresent)
		{
			// Anything else in the object is not left/up/forward, so report it rather than drop it.
			if (OutDiagnostics)
			{
				for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : JsonObject->Values)
				{
					const FString Key(Pair.Key.ToView());
					if (Key != TEXT("left") && Key != TEXT("up") && Key != TEXT("forward"))
					{
						OutDiagnostics->Add(FJsonImportDiagnostic{
							EJsonImportDiagnosticKind::UnmatchedKey, Key, TBaseStructure<FVector>::Get(), nullptr, Key, EJson::None });
					}
				}
			}
			InOutVector = VectorFromLUFComponents(Left, Up, Forward, bIsScale);
			return FToolsetJsonImportResult::Imported();
		}
		return FToolsetJsonImportResult::Unhandled();
	}

	TSharedPtr<FJsonObject> FSpatialConverter::RotatorJsonSchema()
	{
		return RequireAllMembers(IsLUFSpatialConversionActive()
			? BuildLeftUpForwardSchema()
			: ToolsetStructToJsonSchema(TBaseStructure<FRotator>::Get()));
	}

	TSharedPtr<FJsonObject> FSpatialConverter::RotatorJsonSchema(TNotNull<const FProperty*> Property)
	{
		if (!IsLUFSpatialConversionActive())
		{
			return RequireAllMembers(StopAtOptionalDefault(Property, PlainPropertySchema(Property)));
		}
		TSharedPtr<FJsonObject> Schema = BuildLeftUpForwardSchema();
		ApplyPropertyDescription(Schema, Property);
		return RequireAllMembers(StopAtOptionalDefault(Property, Schema));
	}

	void FSpatialConverter::ApplyPropertyDescription(
		const TSharedPtr<FJsonObject>& Schema, TNotNull<const FProperty*> Property)
	{
		if (!Schema.IsValid())
		{
			return;
		}
		const TSharedPtr<FJsonObject> PlainSchema = PlainPropertySchema(Property);
		FString Description;
		if (PlainSchema.IsValid() && PlainSchema->TryGetStringField(TEXT("description"), Description) &&
			!Description.IsEmpty())
		{
			Schema->SetStringField(TEXT("description"), Description);
		}
	}

	TSharedPtr<FJsonValue> FSpatialConverter::RotatorToJson(const FRotator& EngineRotator)
	{
		if (!IsLUFSpatialConversionActive())
		{
			return MakeShared<FJsonValueObject>(
				ToolsetStructToJsonData(TBaseStructure<FRotator>::Get(), &EngineRotator));
		}
		double Left = 0.0, Up = 0.0, Forward = 0.0;
		RotatorToLUFDegrees(EngineRotator, Left, Up, Forward);
		TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("left"), Left);
		Object->SetNumberField(TEXT("up"), Up);
		Object->SetNumberField(TEXT("forward"), Forward);
		return MakeShared<FJsonValueObject>(Object);
	}

	FToolsetJsonImportResult FSpatialConverter::ImportLeftUpForwardRotator(
		const TSharedPtr<FJsonObject>& JsonObject, FRotator& InOutRotator,
		TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags)
	{
		const bool bStrict = EnumHasAnyFlags(ImportFlags, EJsonObjectImportFlags::StrictForImmutableStructs);

		// Omitted axes keep the values reported for InOutRotator's current rotation (the same decomposition
		// RotatorToJson uses), as omitted pitch/yaw/roll keep theirs.
		double Left = 0.0, Up = 0.0, Forward = 0.0;
		RotatorToLUFDegrees(InOutRotator, Left, Up, Forward);

		const TCHAR* Names[] = { TEXT("left"), TEXT("up"), TEXT("forward") };
		double* Values[] = { &Left, &Up, &Forward };
		TArray<FString> Missing;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
		{
			if (!JsonObject->HasField(Names[Index]))
			{
				Missing.Add(Names[Index]);
			}
			else if (!JsonObject->TryGetNumberField(Names[Index], *Values[Index]))
			{
				return FToolsetJsonImportResult::Unhandled();
			}
		}

		// An empty object names no axes, so it only counts as left/up/forward when that is the display mode.
		const bool bAnyPresent = Missing.Num() < UE_ARRAY_COUNT(Names);
		const bool bEmptyInLeftUpForward = JsonObject->Values.IsEmpty() && IsLUFSpatialConversionActive();
		if (bStrict && !Missing.IsEmpty() && (bAnyPresent || bEmptyInLeftUpForward))
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("A rotator needs all of left, up and forward, but is missing: %s."), *FString::Join(Missing, TEXT(", "))));
		}
		if (bAnyPresent)
		{
			// Anything else in the object is not left/up/forward, so report it rather than drop it.
			if (OutDiagnostics)
			{
				for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : JsonObject->Values)
				{
					const FString Key(Pair.Key.ToView());
					if (Key != TEXT("left") && Key != TEXT("up") && Key != TEXT("forward"))
					{
						OutDiagnostics->Add(FJsonImportDiagnostic{
							EJsonImportDiagnosticKind::UnmatchedKey, Key, TBaseStructure<FRotator>::Get(), nullptr, Key, EJson::None });
					}
				}
			}
			InOutRotator = RotatorFromLUFDegrees(Left, Up, Forward);
			return FToolsetJsonImportResult::Imported();
		}
		return FToolsetJsonImportResult::Unhandled();
	}
}
