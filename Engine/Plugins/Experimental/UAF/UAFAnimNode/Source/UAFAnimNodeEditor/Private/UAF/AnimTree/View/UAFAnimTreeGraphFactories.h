// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConnectionDrawingPolicy.h"
#include "EdGraphUtilities.h"

class FSlateRect;
class FSlateWindowElementList;
class SGraphNode;
class SGraphPin;
class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;
class UEdGraphSchema;

namespace UE::UAF::AnimNodeEditor
{
	/**
	 * Creates the anim tree node widget, which carries the inline asset selector, and the comment widget for anim tree
	 * graphs, which follows the size auto layout gives a comment.
	 */
	struct FUAFAnimTreeGraphNodeFactory : public FGraphPanelNodeFactory
	{
		virtual TSharedPtr<SGraphNode> CreateNode(UEdGraphNode* InNode) const override;
	};

	/** Create Anim Tree Pose pins for anim tree */
	struct FUAFAnimTreeGraphPinFactory : public FGraphPanelPinFactory
	{
		virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* InPin) const override;
	};

	/** Draws anim tree wires without the arrowhead the base policy puts on the consuming end. */
	class FUAFAnimTreeConnectionDrawingPolicy : public FConnectionDrawingPolicy
	{
	public:
		FUAFAnimTreeConnectionDrawingPolicy(
			int32 InBackLayerID,
			int32 InFrontLayerID,
			float InZoomFactor,
			const FSlateRect& InClippingRect,
			FSlateWindowElementList& InDrawElements);
	};

	struct FUAFAnimTreeConnectionDrawingPolicyFactory : public FGraphPanelPinConnectionFactory
	{
		virtual FConnectionDrawingPolicy* CreateConnectionPolicy(
			const UEdGraphSchema* Schema,
			int32 InBackLayerID,
			int32 InFrontLayerID,
			float ZoomFactor,
			const FSlateRect& InClippingRect,
			FSlateWindowElementList& InDrawElements,
			UEdGraph* InGraphObj) const override;
	};
}
