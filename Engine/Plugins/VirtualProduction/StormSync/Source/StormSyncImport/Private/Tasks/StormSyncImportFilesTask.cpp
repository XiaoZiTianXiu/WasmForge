// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/StormSyncImportFilesTask.h"

#include "StormSyncCoreDelegates.h"
#include "StormSyncImportLog.h"
#include "Subsystems/StormSyncImportSubsystem.h"

void FStormSyncImportFilesTask::Run()
{
	UE_LOGF(LogStormSyncImport, Display, "FStormSyncImportFilesTask::Run for %ls", *Filename);
	UStormSyncImportSubsystem::Get().PerformFileImport(Filename);
	FStormSyncCoreDelegates::OnFileImported.Broadcast(Filename);
}
