// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNodeMeshInterface.h"
#include "MuCOE/Nodes/SCustomizableObjectNode.h"

#include "CONodeSkeletalMeshMake_V2.generated.h"



UCLASS()
class UCONodeSkeletalMeshMake_V2 : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()
	
	// UEdGraphNode
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	
	// UCustomizableObjectNode
	virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual FText GetAddPinButtonText() const override;
	virtual FText GetAddPinButtonTooltipText() const override;
	virtual void AddPinFromUI() override;
	virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;

protected:
	
	// UCustomizableObjectNode
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;
	
private:
	
	FString GetNameForLODPin(const int32& InIndex) const
	{
		return FString::Printf(TEXT("LOD %d"), InIndex);
	}
	
public:
	
	UPROPERTY()
	TArray<FEdGraphPinReference> LODPins;
	
	UPROPERTY()
	FEdGraphPinReference SkeletalMeshPin;
	
	UPROPERTY()
	FEdGraphPinReference OverlayMaterialPin;
	
	UPROPERTY()
	FEdGraphPinReference OverlayMaterialMaxDrawDistancePin;

	UPROPERTY()
	FEdGraphPinReference PostProcessAnimBPPin;
};
