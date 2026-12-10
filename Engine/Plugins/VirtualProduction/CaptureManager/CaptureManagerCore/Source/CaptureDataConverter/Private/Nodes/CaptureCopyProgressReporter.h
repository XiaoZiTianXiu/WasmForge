// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/FileManager.h"

#include "Async/TaskProgress.h"
#include "Async/StopToken.h"

class FCopyProgressReporter final : public FCopyProgress
{
public:

	FCopyProgressReporter(UE::CaptureManager::FTaskProgress::FTask& InTask,
						  UE::CaptureManager::FStopToken InStopToken);

	virtual bool Poll(float InProgress) override;

private:

	UE::CaptureManager::FTaskProgress::FTask& Task;
	UE::CaptureManager::FStopToken StopToken;
};