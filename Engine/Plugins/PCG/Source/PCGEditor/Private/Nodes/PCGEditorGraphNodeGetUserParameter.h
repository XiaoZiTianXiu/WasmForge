// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/PCGEditorGraphNode.h"

#include "PCGEditorGraphNodeGetUserParameter.generated.h"

// @todo_pcg: A 'graph parameter' icon or other symbology on the node would be more UX friendly

UCLASS()
class UPCGEditorGraphGetUserParameter : public UPCGEditorGraphNode
{
	GENERATED_BODY()

public:
	//~ Begin UPCGEditorGraphNode Interface
	virtual void OnRenameNode(const FString& NewName) override;
	virtual bool OnValidateNodeTitle(const FText& NewName, FText& OutErrorMessage) override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	//~ End UPCGEditorGraphNode Interface

	// ~Begin UEdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	// ~End UEdGraphNode interface
};
