// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Playback/Graph/Nodes/AvaPlaybackEditorGraphNode_EventFlow.h"

#include "Playback/Graph/AvaPlaybackEditorGraphSchema.h"
#include "Playback/Nodes/Events/AvaPlaybackNodeFlow.h"

TSubclassOf<UAvaPlaybackNode> UAvaPlaybackEditorGraphNode_EventFlow::GetPlaybackNodeClass() const
{
	return UAvaPlaybackNodeFlow::StaticClass();
}

FName UAvaPlaybackEditorGraphNode_EventFlow::GetInputPinCategory(int32 InputPinIndex) const
{
	return UAvaPlaybackEditorGraphSchema::PC_Event;
}

FName UAvaPlaybackEditorGraphNode_EventFlow::GetOutputPinCategory() const
{
	return UAvaPlaybackEditorGraphSchema::PC_Event;
}
