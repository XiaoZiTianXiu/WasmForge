// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeBoolAnd.generated.h"

class UCustomizableObjectNodeRemapPins;

namespace ENodeTitleType { enum Type : int; }


/** Deprecated. The UCONodeBoolLogicOp node set to the AND operation replaces this node.
 * The BackwardsCompatibleFixup spawns the replacement node and moves the data of this node to it. */
UCLASS()
class UCONodeBoolAnd : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;
	
	virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual void AddPinFromUI() override;
	virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;

protected:
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;
	
private:
	bool IsInputBoolPin(const UEdGraphPin& Pin) const;
	UEdGraphPin* CreateBoolInputPin(const uint16& Index);

public:
	
	UPROPERTY()
	TArray<FEdGraphPinReference> InputBoolPinReferences;
	
private:
	const uint16 MinInputPinCount = 2;
};
