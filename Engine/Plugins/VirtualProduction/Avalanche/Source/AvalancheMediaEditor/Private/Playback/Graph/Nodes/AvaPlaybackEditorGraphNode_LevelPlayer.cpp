// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Playback/Graph/Nodes/AvaPlaybackEditorGraphNode_LevelPlayer.h"

#include "AvaMediaEditorSettings.h"
#include "Playback/Graph/AvaPlaybackEditorGraphSchema.h"
#include "Playback/Nodes/AvaPlaybackNodeLevelPlayer.h"
#include "Slate/SAvaPlaybackEditorGraphNode_Player.h"

TSubclassOf<UAvaPlaybackNode> UAvaPlaybackEditorGraphNode_LevelPlayer::GetPlaybackNodeClass() const
{
	return UAvaPlaybackNodeLevelPlayer::StaticClass();
}

FName UAvaPlaybackEditorGraphNode_LevelPlayer::GetInputPinCategory(int32 InputPinIndex) const
{
	return UAvaPlaybackEditorGraphSchema::PC_Event;
}

FLinearColor UAvaPlaybackEditorGraphNode_LevelPlayer::GetNodeTitleColor() const
{
	return UAvaMediaEditorSettings::Get().PlaybackPlayerNodeColor;
}

TSharedPtr<SGraphNode> UAvaPlaybackEditorGraphNode_LevelPlayer::CreateVisualWidget()
{
	return SNew(SAvaPlaybackEditorGraphNode_Player, this);
}
