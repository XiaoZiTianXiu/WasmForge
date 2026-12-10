// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MusicTypes/MusicalAsset.h"
#include "MusicTypes/MusicHandle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MusicalAsset)


TScriptInterface<IMusicHandle> IMusicalAsset::PrepareToPlay(UObject* PlaybackContext, UAudioComponent* OnComponent,
	float FromSeconds, bool BecomeAuthoritativeClock, const FGameplayTag RegisterAsTaggedClock, bool IsAudition)
{
	TScriptInterface<IMusicHandle> Handle = PrepareToPlay_Internal(PlaybackContext, OnComponent, FromSeconds, IsAudition);
	if (Handle)
	{
		if (BecomeAuthoritativeClock)
		{
			Handle->BecomeGlobalMusicClockAuthority();
		}

		if (RegisterAsTaggedClock.IsValid())
		{
			Handle->RegisterAsTaggedClock(RegisterAsTaggedClock);
		}
	}
	return Handle;
}

TScriptInterface<IMusicHandle> IMusicalAsset::Play(UObject* PlaybackContext, UAudioComponent* OnComponent,
	float FromSeconds, bool BecomeAuthoritativeClock, const FGameplayTag RegisterAsTaggedClock, bool IsAudition)
{
	TScriptInterface<IMusicHandle> Handle = Play_Internal(PlaybackContext, OnComponent, FromSeconds, IsAudition);
	if (Handle)
	{
		if (BecomeAuthoritativeClock)
		{
			Handle->BecomeGlobalMusicClockAuthority();
		}

		if (RegisterAsTaggedClock.IsValid())
		{
			Handle->RegisterAsTaggedClock(RegisterAsTaggedClock);
		}
	}
	return Handle;
}
