// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeConditional.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


UCLASS()
class UCONodeConditional : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()
	
	// Begin EdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

	/** Get the output pin category. Override. */
	virtual FName GetCategory() const;

	// UCustomizableObjectNode interface
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;

protected:
	
	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;

public:

	UPROPERTY()
	FName PinType;
	
	UPROPERTY()
	FEdGraphPinReference ConditionPinReference;
	
	UPROPERTY()
	FEdGraphPinReference TrueOptionPinReference;
	
	UPROPERTY()
	FEdGraphPinReference FalseOptionPinReference;
};


const UCONodeConditional* CastConditional(const UEdGraphNode* Node, FName Type);
UCONodeConditional* CastConditional(UEdGraphNode* Node, FName Type);

#undef UE_API
