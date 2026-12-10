// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerRunIngestAsync.h"
#include "CaptureManagerIngestBlueprintModule.h"
#include "CaptureManagerIngestDispatcher.h"

#include "Modules/ModuleManager.h"

namespace UE::CaptureManager
{

int32 RunIngestAsync(
	ECaptureManagerIngestType IngestType,
	TFunction<UFootageCaptureData*(FText&, int32, const FStopToken&)> SyncIngestFn,
	FCaptureManagerIngestSuccess OnSuccess,
	FCaptureManagerIngestFailed OnFailure
)
{
	FCaptureManagerIngestBlueprintModule& Module = FModuleManager::GetModuleChecked<FCaptureManagerIngestBlueprintModule>("CaptureManagerIngestBlueprint");
	return Module.GetDispatcher().Enqueue(
		IngestType,
		MoveTemp(SyncIngestFn),
		MoveTemp(OnSuccess),
		MoveTemp(OnFailure)
	);
}

bool CancelIngest(int32 InIngestId)
{
	FCaptureManagerIngestBlueprintModule& Module = FModuleManager::GetModuleChecked<FCaptureManagerIngestBlueprintModule>("CaptureManagerIngestBlueprint");
	return Module.GetDispatcher().CancelIngest(InIngestId);
}

} // namespace UE::CaptureManager
