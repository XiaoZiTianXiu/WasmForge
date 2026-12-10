// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Profile/MediaProfileBlueprintLibrary.h"

#include "Profile/IMediaProfileManager.h"


UMediaProfile* UMediaProfileBlueprintLibrary::GetMediaProfile()
{
	return IMediaProfileManager::Get().GetCurrentMediaProfile();
}


void UMediaProfileBlueprintLibrary::SetMediaProfile(UMediaProfile* MediaProfile)
{
	return IMediaProfileManager::Get().SetCurrentMediaProfile(MediaProfile);
}


TArray<UProxyMediaSource*> UMediaProfileBlueprintLibrary::GetAllMediaSourceProxy()
{
	return IMediaProfileManager::Get().GetAllMediaSourceProxy();
}


TArray<UProxyMediaOutput*> UMediaProfileBlueprintLibrary::GetAllMediaOutputProxy()
{
	return IMediaProfileManager::Get().GetAllMediaOutputProxy();
}
