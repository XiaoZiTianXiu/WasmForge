// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Playback/Graph/Nodes/AvaPlaybackEditorGraphNode_Root.h"

#include "AvaMediaEditorSettings.h"
#include "Playback/Nodes/AvaPlaybackNodeRoot.h"
#include "Slate/SAvaPlaybackEditorGraphNode_Root.h"

#define LOCTEXT_NAMESPACE "AvaPlaybackEditorGraphNode_Root"

TSubclassOf<UAvaPlaybackNode> UAvaPlaybackEditorGraphNode_Root::GetPlaybackNodeClass() const
{
	return UAvaPlaybackNodeRoot::StaticClass();
}

FLinearColor UAvaPlaybackEditorGraphNode_Root::GetNodeTitleColor() const
{
	return UAvaMediaEditorSettings::Get().PlaybackChannelsNodeColor;
}

bool UAvaPlaybackEditorGraphNode_Root::CanUserDeleteNode() const
{
	return false;
}

bool UAvaPlaybackEditorGraphNode_Root::CanDuplicateNode() const
{
	return false;
}

TSharedPtr<SGraphNode> UAvaPlaybackEditorGraphNode_Root::CreateVisualWidget()
{
	return SNew(SAvaPlaybackEditorGraphNode_Root, this);
}

#undef LOCTEXT_NAMESPACE
