// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Core/ResourcesCache/TextureShareCoreResourcesCacheItem.h"
#include "Core/TextureShareCoreTime.h"
#include "Module/TextureShareCoreLog.h"

#if PLATFORM_WINDOWS
THIRD_PARTY_INCLUDES_START
#include "Windows/AllowWindowsPlatformTypes.h"
#include <handleapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_END
#endif

//////////////////////////////////////////////////////////////////////////////////////////////
// FTextureShareCoreResourcesCacheItem
//////////////////////////////////////////////////////////////////////////////////////////////
void FTextureShareCoreResourcesCacheItem::ReleaseHandle()
{
	// Release handles:
	if (bNeedReleaseNTHandle && Handle.NTHandle)
	{
		CloseHandle(Handle.NTHandle);
		Handle.NTHandle = nullptr;
	}
}

void FTextureShareCoreResourcesCacheItem::UpdateLastAccessTime()
{
	LastAccessTime = FTextureShareCoreTime::Cycles64();
}

bool FTextureShareCoreResourcesCacheItem::IsResourceUnused(const uint32 InMilisecondsTimeOut) const
{
	const uint64 ElaspsedCycle64    = FTextureShareCoreTime::Cycles64() - LastAccessTime;
	const uint32 ElapsedMiliseconds = FTextureShareCoreTime::Cycles64ToMiliseconds(ElaspsedCycle64);

	return ElapsedMiliseconds > InMilisecondsTimeOut;
}
