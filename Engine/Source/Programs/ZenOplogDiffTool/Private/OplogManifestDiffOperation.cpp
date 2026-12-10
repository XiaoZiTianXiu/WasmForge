// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OplogManifestDiffOperation.h"
#include "ZenOplogDiffLogging.h"
#include "Experimental/DiffCompactBinary.h"
#include "Experimental/ZenOplogDiff.h"
#include "Tasks/Task.h"

FOplogManifestDiff::FOplogManifestDiff(FString Manifest1, FString Manifest2)
	: ManifestToDiff1(Manifest1)
	, ManifestToDiff2(Manifest2)
{
}

IOplogDiffOperation::ERunningState FOplogManifestDiff::Run()
{
	if (!LoadManifests())
	{
		UE_LOGF(LogZenOplogDiffTool, Error, "Failed to load manifests");
		return ERunningState::Error;
	}
	UE_LOGF(LogZenOplogDiffTool, Display, "Diffing oplogs...");
	DiffResults = DiffManifests(Manifest1, Manifest2);

	return ERunningState::Success;
}

bool FOplogManifestDiff::LoadManifests()
{
	UE_LOGF(LogZenOplogDiffTool, Display, "Loading oplogs...");
	TArray<UE::Tasks::FTask> LoadingTasks;
	TAtomic<bool> bLoadedOk = true;
	LoadingTasks.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, &bLoadedOk]()
	{
		UE::FLoadOplogManifestResult LoadedManifest1 = UE::LoadOplogManifestFromFile(ManifestToDiff1);
		if (LoadedManifest1.Result != UE::FLoadOplogManifestResult::EStatus::Ok)
		{
			UE_LOGF(LogZenOplogDiffTool, Error, "Failed to load manifest from file %ls", *ManifestToDiff1);
			bLoadedOk = false;
		}
		else
		{
			Manifest1 = MoveTemp(*LoadedManifest1.Manifest);
		}
	}));
	LoadingTasks.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, &bLoadedOk]()
	{
		UE::FLoadOplogManifestResult LoadedManifest2 = UE::LoadOplogManifestFromFile(ManifestToDiff2);
		if (LoadedManifest2.Result != UE::FLoadOplogManifestResult::EStatus::Ok)
		{
			UE_LOGF(LogZenOplogDiffTool, Error, "Failed to load manifest from file %ls", *ManifestToDiff2);
			bLoadedOk = false;
		}
		else
		{
			Manifest2 = MoveTemp(*LoadedManifest2.Manifest);
		}
	}));
	UE::Tasks::Wait(LoadingTasks);

	return bLoadedOk;
}
