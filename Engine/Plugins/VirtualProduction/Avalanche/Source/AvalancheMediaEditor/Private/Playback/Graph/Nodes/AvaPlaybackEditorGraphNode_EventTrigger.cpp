// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Playback/Graph/Nodes/AvaPlaybackEditorGraphNode_EventTrigger.h"

#include "AvaMediaEditorSettings.h"
#include "Playback/Graph/AvaPlaybackEditorGraphSchema.h"
#include "Playback/Nodes/Events/AvaPlaybackNodeTrigger.h"

TSubclassOf<UAvaPlaybackNode> UAvaPlaybackEditorGraphNode_EventTrigger::GetPlaybackNodeClass() const
{
	return UAvaPlaybackNodeTrigger::StaticClass();
}

FName UAvaPlaybackEditorGraphNode_EventTrigger::GetOutputPinCategory() const
{
	return UAvaPlaybackEditorGraphSchema::PC_Event;
}

FLinearColor UAvaPlaybackEditorGraphNode_EventTrigger::GetNodeTitleColor() const
{
	return UAvaMediaEditorSettings::Get().PlaybackEventNodeColor;
}
