// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraphNode_Comment.h"

#include "OptimusEditorGraphNode_Comment.generated.h"

class UOptimusNode_Comment;

DECLARE_DELEGATE(FOptimusCommentNodeSizeChanged);
DECLARE_DELEGATE(FOptimusCommentNodePositionChanged);

UCLASS()
class UOptimusEditorGraphNode_Comment : public UEdGraphNode_Comment
{
	GENERATED_BODY()

public:
	void Construct(UOptimusNode_Comment* InCommentNode);
	void OnModelNodePropertyChanged(UOptimusNode_Comment* InCommentNode);

	void OnPositionChanged();

	void ResizeNode(const FVector2f& NewSize) override;
	void PostPlacedNewNode() override;
	
	FOptimusCommentNodeSizeChanged& GetOnSizeChanged() {return OnSizeChangedDelegate; }
	FOptimusCommentNodePositionChanged& GetOnPositionChanged() {return OnPositionChangedDelegate; }
private:
	FOptimusCommentNodeSizeChanged OnSizeChangedDelegate;
	FOptimusCommentNodePositionChanged OnPositionChangedDelegate;
};
