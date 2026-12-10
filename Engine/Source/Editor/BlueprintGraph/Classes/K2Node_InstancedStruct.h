// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "K2Node_CallFunction.h"
#include "K2Node_ReferenceIdentityInterface.h"
#include "K2Node_InstancedStruct.generated.h"

class UEdGraphPin;
class FBlueprintActionDatabaseRegistrar;

/**
 * Node customization for MakeInstancedStruct(), SetInstancedStructValue(), and GetInstancedStructValue().
 */
UCLASS()
class UK2Node_InstancedStruct : public UK2Node_CallFunction, public IK2Node_ReferenceIdentityInterface
{
	GENERATED_BODY()

	//~ Begin UEdGraphNode Interface
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	//~ End UEdGraphNode Interface

	//~ Begin K2Node Interface
	virtual bool IsConnectionDisallowed(const UEdGraphPin* MyPin, const UEdGraphPin* OtherPin, FString& OutReason) const override;
	//~ End K2Node Interface

	//~ Begin IK2Node_ReferenceIdentityInterface Interface
	/** "InstancedStruct", whose value is the name of the function the node calls. */
	virtual FString GetReferenceFamilyWord() const override;
	virtual bool HasReferenceValue() const override;
	virtual FString GetReferenceValue() const override;
	virtual FString ResolveReferenceValue(const FString& Value, IK2Node_ReferenceIdentityInterface* NodeToConfigure, FString& OutError) const override;
	//~ End IK2Node_ReferenceIdentityInterface Interface

protected:
	//~ UK2Node_CallFunction interface
	virtual bool CanToggleNodePurity() const override { return false; }
	//~ End UK2Node_CallFunction interface
};

