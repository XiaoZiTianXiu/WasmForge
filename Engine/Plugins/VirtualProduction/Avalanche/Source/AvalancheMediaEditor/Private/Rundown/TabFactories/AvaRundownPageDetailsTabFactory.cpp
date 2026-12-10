// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownPageDetailsTabFactory.h"

#include "Rundown/AvaRundownEditor.h"
#include "Rundown/DetailsView/SAvaRundownPageDetails.h"

const FName FAvaRundownPageDetailsTabFactory::TabID(TEXT("MotionDesignRundownPageDetails"));

#define LOCTEXT_NAMESPACE "AvaPageDetailsTabFactory"

FAvaRundownPageDetailsTabFactory::FAvaRundownPageDetailsTabFactory(const TSharedPtr<FAvaRundownEditor>& InRundownEditor)
	: FAvaRundownTabFactory(TabID, InRundownEditor)
{
	TabLabel = LOCTEXT("RundownPageDetails_TabLabel", "Page Details");
	TabIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details");

	bIsSingleton = true;

	ViewMenuDescription = LOCTEXT("RundownPageDetails_ViewMenu_Desc", "Page Details");
	ViewMenuTooltip = LOCTEXT("RundownPageDetails_ViewMenu_ToolTip", "Page Details");
}

TSharedRef<SWidget> FAvaRundownPageDetailsTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	return SNew(SAvaRundownPageDetails, RundownEditorWeak.Pin());
}

#undef LOCTEXT_NAMESPACE
