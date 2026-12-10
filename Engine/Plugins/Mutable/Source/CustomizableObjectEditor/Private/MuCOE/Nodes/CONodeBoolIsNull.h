// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeBoolIsNull.generated.h"

class UCustomizableObjectNodeRemapPins;

namespace ENodeTitleType { enum Type : int; }

UCLASS()
class UCONodeBoolIsNull : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()
	
protected:
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;
	
	virtual bool CanConnect(const UEdGraphPin* InInputPin, const UEdGraphPin* InOutputPin, bool& bOutIsOtherNodeBlocklisted,
		bool& bOutArePinsCompatible) const override;
	
	UPROPERTY();
	FEdGraphPinReference ResourcePin;
	
	UPROPERTY();
	FName PinType;
};