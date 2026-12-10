// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraphNode_Comment.h"

#include "Editor/PCGGraphComment.h"

#include "PCGEditorGraphNodeComment.generated.h"


UCLASS()
class UPCGEditorGraphNodeComment : public UEdGraphNode_Comment
{
	GENERATED_BODY()

public:
	// ~Begin UObject interface
	virtual void PostTransacted(const FTransactionObjectEvent& TransactionEvent) override;
	// ~End UObject interface
	
	void InitializeFromNodeData(const FPCGGraphCommentNodeData& NodeData);
	// Export version is the import version in FPCGGraphCommentNodeData
};