// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/WorldPartitionPackageHelper.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "Engine/Level.h"
#include "Engine/LevelStreamingGCHelper.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobalsInternal.h"

void FWorldPartitionPackageHelper::UnloadPackage(UPackage* InPackage)
{
	TrashObject(InPackage);

	// World specific
	if (UWorld* PackageWorld = UWorld::FindWorldInPackage(InPackage))
	{
		PackageWorld->ClearFlags(RF_Standalone);

		if (PackageWorld->PersistentLevel)
		{
			// Manual cleanup of level since world was not initialized
			PackageWorld->PersistentLevel->CleanupLevel(/*bCleanupResources*/ true, /*bUnloadFromEditor*/true);

			if (PackageWorld->PersistentLevel->IsUsingExternalObjects())
			{
				ForEachObjectWithOuter(PackageWorld->PersistentLevel, [](UObject* InObject)
				{
					if (UPackage* ExternalPackage = InObject->GetExternalPackage())
					{
						TrashObject(ExternalPackage);
					}
				}, EGetObjectsFlags::IncludeNestedObjects);
			}
		}
	}
}

#endif