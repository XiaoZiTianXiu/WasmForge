// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/View/UAFAnimTreeGraphFactories.h"

#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "UAF/AnimTree/View/SUAFAnimTreeGraphNode.h"
#include "UAF/AnimTree/View/SUAFAnimTreeGraphNodeComment.h"
#include "UAF/AnimTree/View/SUAFAnimTreePosePin.h"

namespace UE::UAF::AnimNodeEditor
{
	TSharedPtr<SGraphNode> FUAFAnimTreeGraphNodeFactory::CreateNode(UEdGraphNode* InNode) const
	{
		if (UUAFAnimTreeEdGraphNode* AnimTreeNode = Cast<UUAFAnimTreeEdGraphNode>(InNode))
		{
			return SNew(SUAFAnimTreeGraphNode, AnimTreeNode);
		}

		// Comments are engine nodes, so the schema check keeps other graphs on the engine's own comment widget
		if (UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(InNode))
		{
			if (CommentNode->GetSchema()->IsA<UUAFAnimTreeEdGraphSchema>())
			{
				return SNew(SUAFAnimTreeGraphNodeComment, CommentNode);
			}
		}

		return nullptr;
	}

	TSharedPtr<SGraphPin> FUAFAnimTreeGraphPinFactory::CreatePin(UEdGraphPin* InPin) const
	{
		if (InPin->GetSchema()->IsA<UUAFAnimTreeEdGraphSchema>() && InPin->PinType.PinCategory == UUAFAnimTreeEdGraphSchema::PC_Pose)
		{
			return SNew(SUAFAnimTreePosePin, InPin);
		}

		return nullptr;
	}

	FUAFAnimTreeConnectionDrawingPolicy::FUAFAnimTreeConnectionDrawingPolicy(
		int32 InBackLayerID,
		int32 InFrontLayerID,
		float InZoomFactor,
		const FSlateRect& InClippingRect,
		FSlateWindowElementList& InDrawElements)
		: FConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements)
	{
		// Don't draw arrowheads.
		ArrowImage = nullptr;
		ArrowRadius = FVector2f::ZeroVector;
	}

	FConnectionDrawingPolicy* FUAFAnimTreeConnectionDrawingPolicyFactory::CreateConnectionPolicy(
		const UEdGraphSchema* Schema,
		int32 InBackLayerID,
		int32 InFrontLayerID,
		float ZoomFactor,
		const FSlateRect& InClippingRect,
		FSlateWindowElementList& InDrawElements,
		UEdGraph* InGraphObj) const
	{
		if (Schema == nullptr || !Schema->IsA<UUAFAnimTreeEdGraphSchema>())
		{
			return nullptr;
		}

		return new FUAFAnimTreeConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, ZoomFactor, InClippingRect, InDrawElements);
	}
}
