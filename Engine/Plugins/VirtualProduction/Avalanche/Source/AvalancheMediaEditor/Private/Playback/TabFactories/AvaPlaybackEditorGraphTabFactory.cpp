// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaPlaybackEditorGraphTabFactory.h"

#include "GraphEditor.h"
#include "Playback/AvaPlaybackGraphEditor.h"

const FName FAvaPlaybackEditorGraphTabFactory::TabID(TEXT("MotionDesignPlaybackGraph"));

#define LOCTEXT_NAMESPACE "AvaPlaybackEditorGraphTabFactory"

FAvaPlaybackEditorGraphTabFactory::FAvaPlaybackEditorGraphTabFactory(const TSharedPtr<FAvaPlaybackGraphEditor>& InPlaybackEditor)
	: FAvaPlaybackTabFactory(TabID, InPlaybackEditor)
{
	TabLabel = LOCTEXT("PlaybackGraph_TabLabel", "Playback Graph");
	TabIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x");

	bIsSingleton = true;

	ViewMenuDescription = LOCTEXT("PlaybackGraph_ViewMenu_Desc", "Playback Graph");
	ViewMenuTooltip = LOCTEXT("PlaybackGraph_ViewMenu_ToolTip", "Playback Graph");
}

TSharedRef<SWidget> FAvaPlaybackEditorGraphTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	TSharedRef<FAvaPlaybackGraphEditor> PlaybackEditor = PlaybackEditorWeak.Pin().ToSharedRef();	
	return PlaybackEditor->CreateGraphEditor();
}

#undef LOCTEXT_NAMESPACE
