// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/PCGEditorGraphNode.h"

#include "PCGEditorGraphNodeOutput.generated.h"

namespace ENodeTitleType { enum Type : int; }

UCLASS()
class UPCGEditorGraphNodeOutput : public UPCGEditorGraphNode
{
	GENERATED_BODY()

public:
	UPCGEditorGraphNodeOutput(const FObjectInitializer& ObjectInitializer)
		: Super(ObjectInitializer)
	{
		bCanRenameNode = false;
	}

	// ~Begin UEdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual void AllocateDefaultPins() override;
	virtual bool CanUserDeleteNode() const override { return false; }
	virtual bool CanDuplicateNode() const override { return false; }
	virtual void ReconstructNode() override;
	// ~End UEdGraphNode interface
};
