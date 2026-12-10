// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Param/ParamType.h"
#include "RigVMCore/RigVMTrait.h"
#include "RigVMTrait_UAFNotifyParameters.generated.h"

#define UE_API UAF_API

class FRigVMTraitScope;

// Represents a single publicly-exposed property on the notify class.
USTRUCT(BlueprintInternalUseOnly)
struct FUAFNotifyParameterInfo
{
	GENERATED_BODY()

	FUAFNotifyParameterInfo() = default;

	FUAFNotifyParameterInfo(FName InName, const FAnimNextParamType& InType)
		: Name(InName)
		, Type(InType)
	{}

	UPROPERTY(EditAnywhere, Category = "Notify Parameters")
	FName Name = NAME_None;

	UPROPERTY(EditAnywhere, Category = "Notify Parameters")
	FAnimNextParamType Type = FAnimNextParamType(FAnimNextParamType::EValueType::Bool);
};


// Trait emitting one Output pin per exposed UProperty of NotifyClass on RigVM Handle Notify Events.
USTRUCT(meta = (DisplayName = "UAF Notify Parameters", Category = "Notify Handler", Keywords = "Notify,Handler,Payload,Param"))
struct FRigVMTrait_UAFNotifyParameters : public FRigVMTrait
{
	GENERATED_BODY()

#if WITH_EDITOR
	UE_API virtual void GetProgrammaticPins(URigVMController* InController, int32 InParentPinIndex, const URigVMPin* InTraitPin, const FString& InDefaultValue, FRigVMPinInfoArray& OutPinArray) const override;
	UE_API virtual bool ShouldCreatePinForProperty(const FProperty* InProperty) const override;
	// Sub-pins emit values. Render on the output side of the host node.
	virtual ERigVMPinDirection GetPreferredDirection() const override { return ERigVMPinDirection::Output; }
#endif

	// Write each parameter off InNotifyInstance into its output handle.
	UE_API void PopulateOutputs(const FRigVMTraitScope& InTraitScope, const UObject* InNotifyInstance) const;

	// The notify subclass driving the pin schema. Set from the handler's NotifyClass each compile.
	UPROPERTY(VisibleAnywhere, Category = "Notify", meta=(AllowedClasses="/Script/Engine.AnimNotify,/Script/Engine.AnimNotifyState"))
	TSoftClassPtr<UObject> NotifyClass;

	// Ordered UProperty metadata, rebuilt each compile (runtime contract).
	UPROPERTY(VisibleAnywhere, Category = "Notify", meta=(DetailsOnly, TitleProperty = "Name"))
	TArray<FUAFNotifyParameterInfo> Parameters;
};

#undef UE_API
