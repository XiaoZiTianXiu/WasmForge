// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/View/SUAFAnimTreeGraphNodeComment.h"

#include "EdGraphNode_Comment.h"

namespace UE::UAF::AnimNodeEditor
{
	void SUAFAnimTreeGraphNodeComment::Construct(const FArguments& InArgs, UEdGraphNode_Comment* InNode)
	{
		SGraphNodeComment::Construct(SGraphNodeComment::FArguments(), InNode);
	}

	FVector2D SUAFAnimTreeGraphNodeComment::ComputeDesiredSize(float LayoutScaleMultiplier) const
	{
		// Every node in a panel has its desired size computed each frame, culled ones included, so this is sure to see
		// the change, where Tick would miss a comment that sat off screen before it grew. While the user drags a corner
		// the widget drives the node instead, and keeps the two in step itself.
		if (!bUserIsDragging && GraphNode != nullptr)
		{
			const FVector2f NodeSize = GraphNode->GetSize();
			if (FVector2f(UserSize) != NodeSize)
			{
				// UserSize is what the rest of the widget draws and hit tests with, not only what it reports here
				const_cast<SUAFAnimTreeGraphNodeComment*>(this)->UserSize = NodeSize;
			}
		}

		return SGraphNodeComment::ComputeDesiredSize(LayoutScaleMultiplier);
	}
}
