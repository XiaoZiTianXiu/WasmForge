// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/ToolsetRegistryTestFactory.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ToolsetRegistry
{
	void FToolsetRegistryTestFactory::CleanupUnloadingObjectsForTesting(
		FToolsetRegistry& Registry, TArrayView<UObject*> UnloadingObjects)
	{
		Registry.OnCleanupUnloadingObjects(UnloadingObjects);
	}

	void FToolsetRegistryTestFactory::ReplaceReinstancedToolsetsForTesting(
		FToolsetRegistry& Registry, const TMap<UClass*, UClass*>& ReinstancedClasses)
	{
		Registry.ReplaceReinstancedToolsets(ReinstancedClasses);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS

