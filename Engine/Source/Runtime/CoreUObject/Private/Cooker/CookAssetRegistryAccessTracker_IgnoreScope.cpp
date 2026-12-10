// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cooker/CookAssetRegistryAccessTracker_IgnoreScope.h"

namespace UE::CookAssetRegistryAccessTracker
{
	static thread_local bool bIgnoreAccessTracker = false;

	FIgnoreScope::FIgnoreScope()
		: bPreviousValue(bIgnoreAccessTracker)
	{
		bIgnoreAccessTracker = true;
	}

	FIgnoreScope::~FIgnoreScope()
	{
		bIgnoreAccessTracker = bPreviousValue;
	}

	bool FIgnoreScope::ShouldIgnoreAccessTracker()
	{
		return bIgnoreAccessTracker;
	}
}
