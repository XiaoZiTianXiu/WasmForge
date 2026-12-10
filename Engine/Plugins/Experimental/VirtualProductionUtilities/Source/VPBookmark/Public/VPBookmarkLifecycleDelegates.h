// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


class UVPBookmark;


class VPBOOKMARK_API FVPBookmarkLifecycleDelegates
{
public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FVPBookmarkLifecycleDelegate, UVPBookmark*);

	static FVPBookmarkLifecycleDelegate& GetOnBookmarkCreated();
	static FVPBookmarkLifecycleDelegate& GetOnBookmarkDestroyed();
	static FVPBookmarkLifecycleDelegate& GetOnBookmarkCleared();
};
