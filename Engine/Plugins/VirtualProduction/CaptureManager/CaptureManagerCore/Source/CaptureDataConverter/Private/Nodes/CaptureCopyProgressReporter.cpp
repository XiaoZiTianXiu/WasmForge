// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureCopyProgressReporter.h"

FCopyProgressReporter::FCopyProgressReporter(UE::CaptureManager::FTaskProgress::FTask& InTask,
											 UE::CaptureManager::FStopToken InStopToken)
	: Task(InTask)
	, StopToken(MoveTemp(InStopToken))
{
}

bool FCopyProgressReporter::Poll(float InProgress)
{
	Task.Update(InProgress);

	return !StopToken.IsStopRequested();
}