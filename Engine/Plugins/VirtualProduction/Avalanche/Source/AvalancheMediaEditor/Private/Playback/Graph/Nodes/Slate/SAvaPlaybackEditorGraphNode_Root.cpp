// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAvaPlaybackEditorGraphNode_Root.h"
#include "EdGraph/EdGraphPin.h"
#include "Playback/Graph/AvaPlaybackEditorGraphSchema.h"
#include "Playback/Graph/Pins/Slate/SAvaPlaybackEditorGraphPin_Channel.h"
#include "SGraphNode.h"
#include "SGraphPin.h"

TSharedPtr<SGraphPin> SAvaPlaybackEditorGraphNode_Root::CreatePinWidget(UEdGraphPin* Pin) const
{
	if (Pin->PinType.PinCategory == UAvaPlaybackEditorGraphSchema::PC_ChannelFeed)
	{
		return SNew(SAvaPlaybackEditorGraphPin_Channel, Pin);
	}
	return SGraphNode::CreatePinWidget(Pin);
}
