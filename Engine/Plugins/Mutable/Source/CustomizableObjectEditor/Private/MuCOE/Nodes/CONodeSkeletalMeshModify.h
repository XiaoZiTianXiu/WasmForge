// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/GenerateMutableSource/GenerateMutableSource.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "CONodeSkeletalMeshModify.generated.h"


/** Method used to identify a MaterialSlot to Modify. */
UENUM()
enum class EMaterialSlotSearchType
{
	/** Use Name to identify the MaterialSlot. */
	Name,

	/** Use Index to identify the MaterialSlot. */
	Index
};

/** Base class for all skeletal mesh slot pins. */
UCLASS()
class UCONodeMutableSkeletalMeshModifySlotPinData : public UCustomizableObjectNodePinData
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = Slot, meta=(DisplayName="Search By"))
	EMaterialSlotSearchType SearchMaterialSlotBy = EMaterialSlotSearchType::Name;

	/** Material slot name to override. */
	UPROPERTY()
	FName SlotName;

	/** Material slot index to override. */
	UPROPERTY()
	int32 SlotIndex = 0;
	
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

};


USTRUCT()
struct FCONodeSkeletalMeshModifySlotPinPair
{
	GENERATED_BODY()
	
	UPROPERTY()
	FEdGraphPinReference SlotMaterialPin;

	UPROPERTY()
	FEdGraphPinReference SlotOverlayMaterialPin;

	UPROPERTY()
	FEdGraphPinReference SlotIdentifierPin;
};


UCLASS()
class UCONodeSkeletalMeshModify : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()

	// UEdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;
	
	// UCustomizableObjectNode interface
	virtual TSharedPtr<IDetailsView> CustomizePinDetails(const UEdGraphPin& Pin) const override;
	virtual bool HasPinViewer() const override;
	virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual FText GetAddPinButtonText() const override;
	virtual FText GetAddPinButtonTooltipText() const override;
	virtual FText GetRemovePinButtonText() const override;
	virtual FText GetRemovePinButtonTooltipText() const override;
	virtual void AddPinFromUI() override;
	virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	virtual bool CanPinBeHidden(const UEdGraphPin& Pin) const override;
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	virtual TArray<FCustomizableObjectNodePinGroup> GetPinGroups() const override;

	// Own Interface : Editable area of the pin name management
	virtual bool CanRenamePin(const UEdGraphPin& Pin) const override;
	virtual EEditablePinNameBoxVisibilityPolicy GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const override;
	virtual void SetPinEditableName(const UEdGraphPin& Pin, const FText& Value) override;
	virtual FText GetPinEditableName(const UEdGraphPin& Pin) const override;
	
	/** Returns true if the given slot pin targets its material slot by index instead of by name. */
	bool IsTargetByIndex(const FCONodeSkeletalMeshModifySlotPinPair& PinPair) const;

	/** Returns the target slot index for the given slot pin pair (only meaningful when IsTargetByIndex is true). */
	int32 GetTargetSlotIndex(const FCONodeSkeletalMeshModifySlotPinPair& PinPair, FMutableGraphGenerationContext& GenerationContext) const;
	/** Returns the target slot name for the given slot pin pair (only meaningful when IsTargetByIndex is false). */
	FName GetTargetSlotName(const FCONodeSkeletalMeshModifySlotPinPair& PinPair, FMutableGraphGenerationContext& GenerationContext) const;

protected:

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;

private:
	
	bool IsSlotMaterialPin(const UEdGraphPin& Pin) const;
	bool IsSlotOverlayMaterialPin(const UEdGraphPin& Pin) const;
	bool IsSlotIdentifierPin(const UEdGraphPin& Pin) const;

	FString GenerateSlotMaterialPinName(int32 Index);
	FText GenerateSlotMaterialPinFriendlyName();

	FString GenerateSlotOverlayMaterialPinName(int32 Index);
	FText GenerateOverlayMaterialPinFriendlyName();

	FString GenerateSlotIdentifierPinName(int32 Index);
	FText GenerateSlotIdentifierPinFriendlyName(EMaterialSlotSearchType SearchType);
	
	UEdGraphPin* CreateSlotMaterialPinForIndex(int32 Index);
	UEdGraphPin* CreateSlotIdentifierPinForIndex(int32 Index, UCONodeMutableSkeletalMeshModifySlotPinData& InPinData);

public:
	
	UPROPERTY()
	FEdGraphPinReference MutableSkeletalMeshInputPin;

	UPROPERTY()
	FEdGraphPinReference PostProcessAnimBPPin;
	
	UPROPERTY()
	FEdGraphPinReference MutableSkeletalMeshOutputPin;

	/** Overlay material of the mesh. Unconnected, it leaves it unchanged. */
	UPROPERTY()
	FEdGraphPinReference OverlayMaterialPin;

	/** Collection of structures where each one of them represents a Material + Overlay Material + Material slot group. */
	UPROPERTY()
	TArray<FCONodeSkeletalMeshModifySlotPinPair> MaterialSlotPinPairs;

};
