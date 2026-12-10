// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "K2Node_CallFunction.h"
#include "K2Node_AnimNextComponentSetVariable.generated.h"

/** A custom node that supports SetVariable functionality */
UCLASS(MinimalAPI)
class UK2Node_AnimNextComponentSetVariable : public UK2Node_CallFunction
{
	GENERATED_BODY()

public:
	UAFUNCOOKEDONLY_API UK2Node_AnimNextComponentSetVariable();

private:
	// //~ Begin UEdGraphNode Interface.
	UAFUNCOOKEDONLY_API virtual void ReconstructNode() override;
	UAFUNCOOKEDONLY_API virtual void PinDefaultValueChanged(UEdGraphPin* Pin) override;
	UAFUNCOOKEDONLY_API virtual void PinConnectionListChanged(UEdGraphPin* Pin) override;
	// //~ End UEdGraphNode Interface.

	//~ Begin K2Node Interface
	UAFUNCOOKEDONLY_API virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& InActionRegistrar) const override;
	UAFUNCOOKEDONLY_API virtual void ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const override;
	UAFUNCOOKEDONLY_API virtual void PreloadRequiredAssets() override;
	//~ End K2Node Interface

	/**
	 * Re-derives CachedPinType from the Variable pin's reference. With bInKeepResolvedTypeObject (reconstruction: load and
	 * compile), a derived type that lost its type object does not replace a cached type that has one; an explicit variable pick
	 * passes false and takes whatever the variable declares.
	 */
	void CachePinType(bool bInKeepResolvedTypeObject = true);
	void PropagateCachedTypeToPin();

	// Cached type of the pin used for regenerating after wildcard is reconstructed
	UPROPERTY()
	FEdGraphPinType CachedPinType;
};
