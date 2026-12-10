// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Synchronization/DisplayClusterRenderSyncHelper.h"

#include "Misc/ScopeLock.h"


// Singleton instance
TUniquePtr<IDisplayClusterRenderSyncHelper> FDisplayClusterRenderSyncHelper::Instance;

// Singleton access mutex
FCriticalSection FDisplayClusterRenderSyncHelper::CritSecInternals;


IDisplayClusterRenderSyncHelper& FDisplayClusterRenderSyncHelper::Get()
{
	if (!Instance)
	{
		FScopeLock Lock(&FDisplayClusterRenderSyncHelper::CritSecInternals);
		if (!Instance)
		{
			Instance = CreateHelper();
		}
	}

	return *Instance.Get();
}
