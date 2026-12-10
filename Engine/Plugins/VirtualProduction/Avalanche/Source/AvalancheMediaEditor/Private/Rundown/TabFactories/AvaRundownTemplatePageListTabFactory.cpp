// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownTemplatePageListTabFactory.h"

#include "Rundown/AvaRundownEditor.h"
#include "Rundown/Pages/Slate/SAvaRundownTemplatePageList.h"

const FName FAvaRundownTemplatePageListTabFactory::TabID(TEXT("MotionDesignTemplateRundownPageList"));

#define LOCTEXT_NAMESPACE "AvaRundownTemplatePageListTabFactory"

FAvaRundownTemplatePageListTabFactory::FAvaRundownTemplatePageListTabFactory(const TSharedPtr<FAvaRundownEditor>& InRundownEditor)
	: FAvaRundownTabFactory(TabID, InRundownEditor)
{
	TabLabel = LOCTEXT("RundownPageList_TabLabel", "Templates");
	TabIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "PlacementBrowser.Icons.All");

	bIsSingleton = true;

	ViewMenuDescription = LOCTEXT("RundownPageList_ViewMenu_Desc", "Templates");
	ViewMenuTooltip = LOCTEXT("RundownPageList_ViewMenu_ToolTip", "Templates");
}

TSharedRef<SWidget> FAvaRundownTemplatePageListTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& InInfo) const
{
	return SNew(SAvaRundownTemplatePageList, RundownEditorWeak.Pin());
}

#undef LOCTEXT_NAMESPACE
