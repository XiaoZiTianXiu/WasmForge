// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphNode.h"

#include "UAFAnimTreeEdGraphOutputNode.generated.h"

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

/**
 * The root of an anim tree graph. Whatever is connected to its single input pin becomes the compiled tree's
 * root descriptor. Exactly one exists per graph and the user cannot delete or duplicate it.
 */
UCLASS(MinimalAPI)
class UUAFAnimTreeEdGraphOutputNode : public UEdGraphNode
{
	GENERATED_BODY()

public:
	/** Name of the sole input pin. */
	static UE_API const FName ResultPinName;

	/** The input pin whose linked node compiles to the tree's root, or null before pins are allocated. */
	UE_API UEdGraphPin* GetInputPin() const;

	// UEdGraphNode interface
	UE_API virtual void AllocateDefaultPins() override;
	UE_API virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	UE_API virtual FText GetTooltipText() const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual bool CanUserDeleteNode() const override;
	UE_API virtual bool CanDuplicateNode() const override;
};

#undef UE_API
