// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

namespace UE::FileSandboxUI
{
/** Summary of a persist operation. */
struct FPersistSummary
{
	/** Number of edited files. */
	int32 Edited = 0;
	/** Number of added files. */
	int32 Added = 0;
	/** Number of deletes files. */
	int32 Deleted = 0;
	
	/** Non-sandbox paths of files that were not persisted. */
	TArray<FString> FailedFiles;
};
}