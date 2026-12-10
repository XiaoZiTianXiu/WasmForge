// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeSkeletalMeshObjectBreak.generated.h"

UCLASS(MinimalAPI)
class UCONodeSkeletalMeshObjectBreakPinData : public UCustomizableObjectNodePinData
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = NoCategory)
	FName TargetMaterialSlotName;
};


UCLASS(MinimalAPI)
class UCONodeSkeletalMeshObjectBreak : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:

	// UEdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override;

	// UCustomizableObjectNode interface
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	virtual FText GetPinEditableName(const UEdGraphPin& Pin) const override;
	virtual void SetPinEditableName(const UEdGraphPin& Pin, const FText& Value) override;
	virtual bool HasPinViewer() const override;
	virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual FText GetAddPinButtonText() const override;
	virtual FText GetAddPinButtonTooltipText() const override;
	virtual EEditablePinNameBoxVisibilityPolicy GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const override;
	virtual void AddPinFromUI() override;
	virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	virtual bool CanRenamePin(const UEdGraphPin& Pin) const override;

	UPROPERTY()
	FEdGraphPinReference InputPassthroughMesh;

	UPROPERTY()
	FEdGraphPinReference OverlayMaterialPin;

	UPROPERTY()
	FEdGraphPinReference OverlayMaterialMaxDrawDistancePin;

	UPROPERTY()
	FEdGraphPinReference PostProcessAnimBPPin;

	UPROPERTY()
	TArray<FEdGraphPinReference> OutputMaterialPins;

protected:

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;

private:

	bool IsMaterialOutputPin(const UEdGraphPin& Pin) const;

	bool CreateMaterialOutputPin(UCONodeSkeletalMeshObjectBreakPinData* InPinData);
	
};

