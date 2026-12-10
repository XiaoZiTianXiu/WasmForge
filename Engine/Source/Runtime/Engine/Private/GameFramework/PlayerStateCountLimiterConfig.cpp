// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFramework/PlayerStateCountLimiterConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PlayerStateCountLimiterConfig)

UPlayerStateCountLimiterConfig::UPlayerStateCountLimiterConfig()
: Super()
{
	Mode = ENetObjectCountLimiterMode::Fill;
	MaxObjectCount = 2;
	Priority = 1.0f;
	// We want the owning connection's player state to have high priority. 
	OwningConnectionPriority = 2.0f;
	bEnableOwnedObjectsFastLane = true;
}
