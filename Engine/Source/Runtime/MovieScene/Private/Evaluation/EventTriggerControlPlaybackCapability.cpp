// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Evaluation/EventTriggerControlPlaybackCapability.h"

namespace UE::MovieScene
{

UE_DEFINE_MOVIESCENE_PLAYBACK_CAPABILITY(FEventTriggerControlPlaybackCapability)

bool FEventTriggerControlPlaybackCapability::IsDisablingEventTriggers(FFrameTime& OutDisabledUntilTime) const
{
	if (DisableEventTriggersUntilTime.IsSet())
	{
		OutDisabledUntilTime = DisableEventTriggersUntilTime.GetValue();
		return true;
	}
	return false;
}

}  // namespace UE::MovieScene

