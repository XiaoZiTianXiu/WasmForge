// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/StormSyncImportBufferTask.h"

#include "StormSyncImportLog.h"
#include "Subsystems/StormSyncImportSubsystem.h"

void FStormSyncImportBufferTask::Run()
{
	if (!Archive.IsValid())
	{
		UE_LOGF(LogStormSyncImport, Error, "FStormSyncImportBufferTask::Run failed on invalid archive");
		return;
	}

	UE_LOGF(LogStormSyncImport, Display, "FStormSyncImportBufferTask::Run for buffer of size %lld", Archive->TotalSize());
	UStormSyncImportSubsystem::Get().PerformBufferImport(PackageDescriptor, MoveTemp(Archive));
}
