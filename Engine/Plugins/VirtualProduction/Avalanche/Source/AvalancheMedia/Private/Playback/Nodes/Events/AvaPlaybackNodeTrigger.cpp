// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Playback/Nodes/Events/AvaPlaybackNodeTrigger.h"
#include "AvaMediaDefines.h"
#include "Internationalization/Text.h"
#include "Playback/Nodes/AvaPlaybackNode.h"

FText UAvaPlaybackNodeTrigger::GetNodeCategoryText() const
{
	return NodeCategory::EventTrigger;
}

void UAvaPlaybackNodeTrigger::TriggerEvent()
{
	bEventTriggered = true;
}

void UAvaPlaybackNodeTrigger::Reset()
{
	bEventTriggered = false;
}

void UAvaPlaybackNodeTrigger::TickEvent(float DeltaTime, FAvaPlaybackEventParameters& OutEventParameters)
{
	if (bEventTriggered)
	{
		OutEventParameters.RequestTriggerEventAction();
	}
}
