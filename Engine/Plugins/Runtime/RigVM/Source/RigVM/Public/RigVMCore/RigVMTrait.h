// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMDefines.h"
#include "RigVMCore/RigVMStruct.h"

#include "RigVMTrait.generated.h"

#if WITH_EDITOR

class URigVMController;
class URigVMNode;

#endif

class FRigVMTraitScope;
struct FRigVMExecuteContext;

/**
 * The base class for all RigVM traits.
 */
USTRUCT()
struct FRigVMTrait : public FRigVMStruct
{
	GENERATED_BODY()

public:

	FRigVMTrait()
	{}

	virtual ~FRigVMTrait() = default;

	// returns the name of the trait (the instance of it on the node)
	FString GetName() const { return Name; }

	// returns the display name of the trait
	virtual FString GetDisplayName() const
	{
		return FString();
	}

#if WITH_EDITOR

	// returns true if this trait can be added to a given node
	virtual bool CanBeAddedToNode(URigVMNode* InNode, FString* OutFailureReason) const { return true; }

	// allows the trait to react when added to a node
	virtual void OnTraitAdded(URigVMController* InController, URigVMNode* InNode) {}

	// allows the trait to return dynamic pins (parent pin index must be INDEX_NONE or point to a valid index of the parent pin in the OutPinArray)
	virtual void GetProgrammaticPins(URigVMController* InController, int32 InParentPinIndex, const URigVMPin* InTraitPin, const FString& InDefaultValue, struct FRigVMPinInfoArray& OutPinArray) const {}

	// allows the trait dynamic pins to be an output, or hidden
	virtual ERigVMPinDirection GetPreferredDirection() const { return ERigVMPinDirection::Input; }

	virtual UScriptStruct* GetTraitSharedDataStruct() const { return nullptr; }

#endif

	// Called when the event unit this trait is attached to starts executing (e.g. User Defined Event), so the trait can write
	// values into its programmatic output pins before the rest of the event reads them
	virtual void OnEventExecute(const FRigVMExecuteContext& InContext, const FRigVMTraitScope& InTraitScope) const {}

#if WITH_EDITOR

	virtual bool ShouldCreatePinForProperty(const FProperty* InProperty) const override
	{
		if(!Super::ShouldCreatePinForProperty(InProperty))
		{
			return false;
		}
		return InProperty->GetFName() != GET_MEMBER_NAME_CHECKED(FRigVMTrait, Name);
	}

	virtual FRigVMStructUpgradeInfo GetUpgradeInfo() const { return FRigVMStructUpgradeInfo(); }
#endif

private:

	// The name of the trait on the node
	UPROPERTY()
	FString Name;
	
	friend class URigVMNode;
	friend class URigVMController;
	friend class FRigVMTraitScope;
};
