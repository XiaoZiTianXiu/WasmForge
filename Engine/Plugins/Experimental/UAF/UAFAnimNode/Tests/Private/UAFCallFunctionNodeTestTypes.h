// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Script/UAFScriptComponent.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"

#include "UAFCallFunctionNodeTestTypes.generated.h"

UENUM()
enum class EUAFCallFunctionTestMode : uint8
{
	First,
	Second,
	Third,
};

/** The inputs the test functions declare, giving the recording script component typed storage to write them into. */
USTRUCT()
struct FUAFCallFunctionTestInputs
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Count = 0;

	UPROPERTY()
	bool bFlag = false;

	UPROPERTY()
	float Weight = 0.0f;

	UPROPERTY()
	double Time = 0.0;

	UPROPERTY()
	int64 Big = 0;

	UPROPERTY()
	uint8 Small = 0;

	UPROPERTY()
	FName Label;

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	FQuat Rotation = FQuat::Identity;

	UPROPERTY()
	FTransform Pose = FTransform::Identity;

	UPROPERTY()
	EUAFCallFunctionTestMode Mode = EUAFCallFunctionTestMode::First;

	UPROPERTY()
	TObjectPtr<UObject> Object = nullptr;
};

namespace UE::UAF::CallFunctionNodeTests
{
	// Ordered record of what a graph update did. The test leaf node and the script component below
	// both append to one instance of this, so a test can assert call ordering as well as call counts.
	struct FCallTrace
	{
		// Ordered events. The script component appends "Call". The test leaf appends "ChildPre" and "ChildPost".
		TArray<FString> Events;

		// Debug name of every function the script component was asked to dispatch
		TArray<FString> DispatchedFunctions;

		// "Name=Value" text of every input the script component was given, in dispatch order
		// The value is empty when the input couldn't be copied
		TArray<FString> DispatchedInputs;

		// Every input the script component copied, each in the member named after it
		// Not reported to GC, so tests only pass rooted objects
		FUAFCallFunctionTestInputs WrittenInputs;

		// Written into every object output of each dispatch, as the value the function returns
		// Not reported to GC, so tests only pass rooted objects
		UObject* ReturnedObject = nullptr;

		// Runs after each dispatch is recorded, so a test can call back in from inside a function call
		TFunction<void()> OnCall;
	};
}

/** Script component that records each CallFunction dispatch instead of running a VM. */
USTRUCT()
struct FUAFCallFunctionTestScriptComponent : public FUAFScriptComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// FUAFScriptComponent interface
	virtual void CallEventByName(TConstStructView<FUAFScriptContextData> InContextData) override
	{
	}

	virtual TConstArrayView<UE::UAF::FScriptEventInfo> GetScriptEvents() override
	{
		return TConstArrayView<UE::UAF::FScriptEventInfo>();
	}

	virtual bool CallFunction(const UE::UAF::FFunctionCall& InCall) override
	{
		if (Trace == nullptr)
		{
			return true;
		}

		Trace->Events.Add(TEXT("Call"));
		Trace->DispatchedFunctions.Add(InCall.Function.GetDebugName());

		// An input that matches no member of FUAFCallFunctionTestInputs by name and type has nowhere to be copied, so it records an empty value.
		for (const UE::UAF::FFunctionArg& Input : InCall.Inputs)
		{
			FString Value;
			if (const FProperty* Property = FUAFCallFunctionTestInputs::StaticStruct()->FindPropertyByName(Input.Name))
			{
				void* Memory = Property->ContainerPtrToValuePtr<void>(&Trace->WrittenInputs);
				if (CopyInput(Input, Property, Memory))
				{
					Property->ExportText_Direct(Value, Memory, Memory, nullptr, PPF_None);
				}
			}
			Trace->DispatchedInputs.Add(Input.Name.ToString() + TEXT("=") + Value);
		}

		if (Trace->OnCall)
		{
			Trace->OnCall();
		}

		if (Trace->ReturnedObject != nullptr)
		{
			for (const UE::UAF::FFunctionArg& Output : InCall.Outputs)
			{
				if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Output.Property))
				{
					ObjectProperty->SetObjectPropertyValue(Output.Memory, Trace->ReturnedObject);
				}
			}
		}
		return true;
	}

	// Copies an input whose value already has InProperty's type, without the conversions a real script component makes.
	static bool CopyInput(const UE::UAF::FFunctionArg& InInput, const FProperty* InProperty, void* OutMemory)
	{
		if (InInput.Property != nullptr && InInput.Property->SameType(InProperty))
		{
			InProperty->CopyCompleteValue(OutMemory, InInput.Memory);
			return true;
		}

		const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty);
		if (InInput.Struct != nullptr && StructProperty != nullptr && StructProperty->Struct == InInput.Struct)
		{
			InInput.Struct->CopyScriptStruct(OutMemory, InInput.Memory);
			return true;
		}

		const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InProperty);
		if (InInput.Enum != nullptr && EnumProperty != nullptr && EnumProperty->GetEnum() == InInput.Enum)
		{
			EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(OutMemory, static_cast<int64>(*static_cast<const int32*>(InInput.Memory)));
			return true;
		}

		return false;
	}

	// The trace this component appends to.
	// Not a UPROPERTY: the test owns the trace and it outlives the asset instance.
	UE::UAF::CallFunctionNodeTests::FCallTrace* Trace = nullptr;
};

/**
 * Shared data for the recording leaf node.
 *
 * Reflected so a test can hand it to a modifier as its input, which is what lets a test build
 * its graph through CreateInstance the way the runtime does.
 */
USTRUCT(meta = (Hidden))
struct FUAFCallFunctionTestLeafDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	// FUAFAnimNodeDesc impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;

	// The trace the leaf this creates appends to.
	// Not a UPROPERTY: the test owns the trace and it outlives every node built from this.
	UE::UAF::CallFunctionNodeTests::FCallTrace* Trace = nullptr;
};
