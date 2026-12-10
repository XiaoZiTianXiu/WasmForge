// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeClipSkeletalMeshWithPrimitive.generated.h"

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


UCLASS()
class UCONodeClipSkeletalMeshWithPrimitive : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = ClipPrimitive)
	EFaceCullStrategy FaceCullStrategy = EFaceCullStrategy::AllVerticesCulled;

	UPROPERTY()
	FEdGraphPinReference BaseSkeletalMeshPin;

	UPROPERTY()
	FEdGraphPinReference ClipPrimitivePin;

	UPROPERTY()
	FEdGraphPinReference OutputSkeletalMeshPin;

	// EdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

protected:

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
};
