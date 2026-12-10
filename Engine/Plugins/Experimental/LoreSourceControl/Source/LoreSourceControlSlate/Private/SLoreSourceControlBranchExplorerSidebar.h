// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/SlateDelegates.h"
#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "Types/SlateEnums.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

/** Strip on an edge of the branch explorer that stands in for a side panel, clicked to show or hide it */
class SLoreSourceControlBranchExplorerSidebar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlBranchExplorerSidebar) {}
		SLATE_ARGUMENT(FText, Label)
		/** Edge of the explorer the strip sits on, with the panel docked next to it */
		SLATE_ARGUMENT_DEFAULT(EHorizontalAlignment, Edge) = HAlign_Right;
		SLATE_ATTRIBUTE(bool, IsPanelExpanded)
		SLATE_EVENT(FOnClicked, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	TAttribute<bool> IsPanelExpanded;
	EHorizontalAlignment Edge = HAlign_Right;
};
