// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VPBookmarkLifecycleDelegates.h"


FVPBookmarkLifecycleDelegates::FVPBookmarkLifecycleDelegate& FVPBookmarkLifecycleDelegates::GetOnBookmarkCreated()
{
	static FVPBookmarkLifecycleDelegate OnBookmarkCreated;
	return OnBookmarkCreated;
}


FVPBookmarkLifecycleDelegates::FVPBookmarkLifecycleDelegate& FVPBookmarkLifecycleDelegates::GetOnBookmarkDestroyed()
{
	static FVPBookmarkLifecycleDelegate OnBookmarkDestroyed;
	return OnBookmarkDestroyed;
}


FVPBookmarkLifecycleDelegates::FVPBookmarkLifecycleDelegate& FVPBookmarkLifecycleDelegates::GetOnBookmarkCleared()
{
	static FVPBookmarkLifecycleDelegate OnBookmarkCleared;
	return OnBookmarkCleared;
}
