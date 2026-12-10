// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphNodeComment.h"

class UEdGraphNode_Comment;

namespace UE::UAF::AnimNodeEditor
{
	/**
	 * The engine comment widget, following changes made to the comment node's size from outside the widget.
	 *
	 * SGraphNodeComment reads the node's size only when it is built. Auto layout refits comments around the nodes they
	 * hold, and getting a panel to rebuild the widget takes a graph notification, which for this schema purges every
	 * node widget in every panel showing the graph - UUAFAnimTreeEdGraphSchema keeps the engine's default of purging on
	 * any modification.
	 *
	 * TWidgetTypeTraits is deliberately not specialized as it is for SGraphNodeComment. The size is picked up while
	 * computing desired size, which a widget cached by an invalidation panel can skip, so this one opts out of caching.
	 */
	class SUAFAnimTreeGraphNodeComment : public SGraphNodeComment
	{
	public:
		SLATE_BEGIN_ARGS(SUAFAnimTreeGraphNodeComment) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, UEdGraphNode_Comment* InNode);

		// SWidget interface
		virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	};
}
