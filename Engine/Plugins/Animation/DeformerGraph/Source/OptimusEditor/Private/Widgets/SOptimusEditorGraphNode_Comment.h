// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphNodeComment.h"

class UOptimusEditorGraphNode_Comment;
class UEdGraphNode_Comment;



class SOptimusEditorGraphNode_Comment : 
	public SGraphNodeComment
{
public:
	SLATE_BEGIN_ARGS(SOptimusEditorGraphNode_Comment) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UOptimusEditorGraphNode_Comment* InGraphNode);

	FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	void EndUserInteraction() const override;
private:
	void OnSizeChanged();
	void OnPositionChanged();

};
