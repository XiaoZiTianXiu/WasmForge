// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cooker/CookAssetRegistryAccessTracker_AddPackageDep.h"

namespace UE::CookAssetRegistryAccessTracker
{
	static thread_local bool bAddPackageDependenciesEnabled = false;

	FAddPackageDependenciesScope::FAddPackageDependenciesScope()
		: bPreviousValue(bAddPackageDependenciesEnabled)
	{
		bAddPackageDependenciesEnabled = true;
	}

	FAddPackageDependenciesScope::~FAddPackageDependenciesScope()
	{
		bAddPackageDependenciesEnabled = bPreviousValue;
	}

	bool FAddPackageDependenciesScope::GetAddPackageDependenciesEnabled()
	{
		return bAddPackageDependenciesEnabled;
	}
}
