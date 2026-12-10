// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/AdderRef.h"
#include "Param/ParamType.h"
#include "RigVMCore/RigVMTrait.h"
#include "StructUtils/PropertyBag.h"
#include "RigVMTrait_UAFEventParameters.generated.h"

#define UE_API UAF_API

// A single parameter declared on an event
USTRUCT()
struct FUAFEventParameterInfo
{
	GENERATED_BODY()

	FUAFEventParameterInfo() = default;

	FUAFEventParameterInfo(FName InName, const FAnimNextParamType& InType)
		: Name(InName)
		, Type(InType)
	{}

	UPROPERTY(EditAnywhere, Category = "Event Parameters")
	FName Name = NAME_None;

	UPROPERTY(EditAnywhere, Category = "Event Parameters")
	FAnimNextParamType Type = FAnimNextParamType(FAnimNextParamType::EValueType::Bool);
};

// Trait emitting one Output pin per declared parameter on a User Defined Event node. The pins are filled from the
// arguments passed to FSystemReference::RunEventByName_ThreadUnsafe / UUAFComponent::RunEventByName_ThreadUnsafe each time the event runs.
USTRUCT(MinimalAPI, meta = (DisplayName = "UAF Event Parameters", Category = "Events", Keywords = "Event,Parameter,Argument,Input", ShowOnlySubPins))
struct FRigVMTrait_UAFEventParameters : public FRigVMTrait
{
	GENERATED_BODY()

#if WITH_EDITOR
	// Only User Defined Events run OnEventExecute, so the trait is useless on any other node, and on a module event it would hide the event from the module
	UE_API virtual bool CanBeAddedToNode(URigVMNode* InNode, FString* OutFailureReason) const override;
	UE_API virtual void GetProgrammaticPins(URigVMController* InController, int32 InParentPinIndex, const URigVMPin* InTraitPin, const FString& InDefaultValue, FRigVMPinInfoArray& OutPinArray) const override;
	UE_API virtual bool ShouldCreatePinForProperty(const FProperty* InProperty) const override;
	// Sub-pins emit values. Render on the output side of the host node.
	virtual ERigVMPinDirection GetPreferredDirection() const override { return ERigVMPinDirection::Output; }
#endif

	// FRigVMTrait interface
	UE_API virtual void OnEventExecute(const FRigVMExecuteContext& InContext, const FRigVMTraitScope& InTraitScope) const override;

	// Ordered parameter declarations. Each one becomes an output pin on the event node, in this order
	UPROPERTY(EditAnywhere, Category = "Event", meta = (DetailsOnly, TitleProperty = "Name"))
	TArray<FUAFEventParameterInfo> Parameters;

private:
	using FEmittedParameterDescs = TArray<FPropertyBagPropertyDesc, TInlineAllocator<8>>;

	// The parameters that get a pin: those with a name and a valid type, first declaration winning on duplicate names
	void GetEmittedParameterDescs(TAdderReserverRef<FPropertyBagPropertyDesc> OutDescs) const;
};

#undef UE_API
