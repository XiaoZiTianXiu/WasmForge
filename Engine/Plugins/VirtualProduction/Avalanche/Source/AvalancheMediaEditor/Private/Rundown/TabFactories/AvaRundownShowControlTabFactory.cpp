// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownShowControlTabFactory.h"

#include "Rundown/AvaRundownEditor.h"
#include "Rundown/ShowControl/SAvaRundownShowControl.h"

const FName FAvaRundownShowControlTabFactory::TabID(TEXT("MotionDesignRundownShowControl"));

#define LOCTEXT_NAMESPACE "AvaRundownShowControlTabFactory"

FAvaRundownShowControlTabFactory::FAvaRundownShowControlTabFactory(const TSharedPtr<FAvaRundownEditor>& InRundownEditor)
	: FAvaRundownTabFactory(TabID, InRundownEditor)
{
	TabLabel = LOCTEXT("RundownShowControl_TabLabel", "Show Control");
	TabIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Settings");

	bIsSingleton = true;
	bShouldAutosize = false;

	ViewMenuDescription = LOCTEXT("RundownShowControl_ViewMenu_Desc", "Show Control");
	ViewMenuTooltip = LOCTEXT("RundownShowControl_ViewMenu_ToolTip", "Show Control");
}

TSharedRef<SWidget> FAvaRundownShowControlTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	return SNew(SAvaRundownShowControl, RundownEditorWeak.Pin());
}

#undef LOCTEXT_NAMESPACE
