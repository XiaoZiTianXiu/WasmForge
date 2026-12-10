// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfiguratorValidatedDragDropOp.h"

#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FDisplayClusterConfiguratorValidatedDragDropOp"


void FDisplayClusterConfiguratorValidatedDragDropOp::Construct()
{
	DefaultHoverText = GetHoverText();
	ResetToDefaultToolTip();

	FDecoratedDragDropOp::Construct();
}

void FDisplayClusterConfiguratorValidatedDragDropOp::SetDropAsInvalid(FText Message)
{
	bCanBeDropped = false;
	CurrentHoverText = !Message.IsEmpty() ? FText::Format(LOCTEXT("HoverText_Formatted", "{0}: {1}"), GetHoverText(), Message) : DefaultHoverText;

	CurrentIconBrush = FAppStyle::GetBrush(TEXT("Graph.ConnectorFeedback.Error"));
}

void FDisplayClusterConfiguratorValidatedDragDropOp::SetDropAsValid(FText Message)
{
	bCanBeDropped = true;
	CurrentHoverText = !Message.IsEmpty() ? FText::Format(LOCTEXT("HoverText_Formatted", "{0}: {1}"), GetHoverText(), Message) : DefaultHoverText;

	CurrentIconBrush = FAppStyle::GetBrush(TEXT("Graph.ConnectorFeedback.OK"));
}

#undef LOCTEXT_NAMESPACE