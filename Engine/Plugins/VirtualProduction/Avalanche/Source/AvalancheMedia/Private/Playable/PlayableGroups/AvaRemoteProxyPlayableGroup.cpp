// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRemoteProxyPlayableGroup.h"

bool UAvaRemoteProxyPlayableGroup::ConditionalBeginPlay(const FAvaInstancePlaySettings& InWorldPlaySettings)
{
	if (!bIsPlaying)
	{
		bIsPlaying = true;
		return true;
	}
	return false;
}

void UAvaRemoteProxyPlayableGroup::RequestEndPlayWorld(bool bInForceImmediate)
{
	bIsPlaying = false;
}