// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Tasks/IStormSyncImportTask.h"

/** Import files from local exported buffer implementation for tasks that need delayed execution */
class FStormSyncImportFilesTask final : public IStormSyncImportSubsystemTask
{
public:
	explicit FStormSyncImportFilesTask(const FString& InFilename) :
		Filename(InFilename)
	{
	}

	virtual void Run() override;

private:
	FString Filename;
};