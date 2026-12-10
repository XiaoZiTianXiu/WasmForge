// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibrary.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByName.h"

#include "CustomizableObjectNodeMacroInstance.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API


/** Base class for all Macro Instance Pins. */
UCLASS(MinimalAPI)
class UCustomizableObjectNodeMacroInstancePinData : public UCustomizableObjectNodePinData
{
	GENERATED_BODY()

public:

	/** Id of the variable associated to a Macro Instance node pin */
	UPROPERTY()
	FGuid VariableId;

};


UCLASS()
class UCustomizableObjectNodeMacroInstanceRemapPins : public UCustomizableObjectNodeRemapPinsByName
{
	GENERATED_BODY()
public:

	// Specific method to decide when two pins are equal
	virtual bool Equal(const UCustomizableObjectNode& Node, const UEdGraphPin& OldPin, const UEdGraphPin& NewPin) const override;

	// Method to use in the RemapPins step of the node reconstruction process
	virtual void RemapPins(const UCustomizableObjectNode& Node, const TArray<UEdGraphPin*>& OldPins, const TArray<UEdGraphPin*>& NewPins, TMap<UEdGraphPin*, UEdGraphPin*>& PinsToRemap, TArray<UEdGraphPin*>& PinsToOrphan) override;
};



UCLASS(MinimalAPI)
class UCustomizableObjectNodeMacroInstance : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()
	
	// EdGraphNode interface
	UE_API virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	UE_API virtual FText GetTooltipText() const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual bool CanUserDeleteNode() const override;
	UE_API virtual UObject* GetJumpTargetForDoubleClick() const override;
	UE_API virtual bool CanJumpToDefinition() const override;
	UE_API virtual void JumpToDefinition() const override;

	// UCustomizableObjectNode interface
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	UE_API virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	UE_API virtual bool IsNodeOutDatedAndNeedsRefresh() override;
	UE_API virtual FString GetRefreshMessage() const override;

	// Node MacroInstance Interface
	/** Given a Macro pin, this function returns its I/O tunnel pin. Nullptr if there is no such tunnel pin, or it is of another variable (the node is out of date). */
	UE_API UEdGraphPin* GetMacroTunnelPin(ECOMacroIOType IONodeType, const FName& PinName) const;

	/** This node's pin for the variable of TunnelPin, a pin of the macro's I/O tunnel node. Nullptr if this node has no pin of that variable (the node is out of date). */
	UE_API UEdGraphPin* GetVariablePin(const UEdGraphPin& TunnelPin) const;

	/** True if the macro this node instantiates is no longer in its Macro Library. */
	UE_API bool IsParentMacroRemoved() const;

protected:

	// UCustomizableObjectNode interface
	UE_API virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	UE_API virtual UCustomizableObjectNodeMacroInstanceRemapPins* CreateRemapPinsDefault() const override;

private:

	/** True if InstancePin, a pin of this node, and TunnelPin are pins of the same variable, or if either pin has no variable id. */
	bool IsSameVariable(const UEdGraphPin& InstancePin, const UEdGraphPin& TunnelPin) const;

public:
	
	/** Macro Library where the macro to instantiate belongs. */
	UPROPERTY(EditAnywhere, Category = MacroInstance)
	TObjectPtr<UCustomizableObjectMacroLibrary> ParentMacroLibrary;

	/** Macro that represent that instantiates the node. */
	UPROPERTY(EditAnywhere, Category = MacroInstance)
	TObjectPtr<UCustomizableObjectMacro> ParentMacro;
};

#undef UE_API
