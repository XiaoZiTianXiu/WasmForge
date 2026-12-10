// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Playable/AvaPlayableGroup.h"
#include "AvaRemoteProxyPlayableGroup.generated.h"

/**
 *	Remote Proxy Playable Group doesn't have a game instance because it is executed remotely.
 */
UCLASS()
class UAvaRemoteProxyPlayableGroup : public UAvaPlayableGroup
{
	GENERATED_BODY()
	
public:
	//~ Begin UAvaPlayableGroup
	virtual bool ConditionalBeginPlay(const FAvaInstancePlaySettings& InWorldPlaySettings) override;
	virtual void RequestEndPlayWorld(bool bInForceImmediate) override;
	//~ End UAvaPlayableGroup
	
	bool bIsPlaying = false;
};