// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioStreamCacheMemoryHandle.h"
#include "ContentStreaming.h"

FAudioStreamCacheMemoryHandle::FAudioStreamCacheMemoryHandle(FName InFeatureName, uint64 InMemoryUseInBytes)
: FeatureName(InFeatureName)
, MemoryUseInBytes(InMemoryUseInBytes)
{
	if (MemoryUseInBytes != 0)
	{
		IStreamingManager::Get().GetAudioStreamingManager().AddMemoryCountedFeature(*this);
	}
}

FAudioStreamCacheMemoryHandle::~FAudioStreamCacheMemoryHandle()
{
	if (MemoryUseInBytes != 0)
	{
		IStreamingManager::Get().GetAudioStreamingManager().RemoveMemoryCountedFeature(*this);
	}
}

void FAudioStreamCacheMemoryHandle::ResetMemoryUseInBytes(uint64 InMemoryUseInBytes)
{
	if (MemoryUseInBytes != 0)
	{
		IStreamingManager::Get().GetAudioStreamingManager().RemoveMemoryCountedFeature(*this);
	}
		
	MemoryUseInBytes = InMemoryUseInBytes;

	if (MemoryUseInBytes != 0)
	{
		IStreamingManager::Get().GetAudioStreamingManager().AddMemoryCountedFeature(*this);
	}
}