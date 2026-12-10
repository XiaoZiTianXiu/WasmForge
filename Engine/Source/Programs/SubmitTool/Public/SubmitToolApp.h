// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Tasks/Task.h"

class ISTSourceControlService;
class FModelInterface;

/**
 * Run the SubmitTool .
 */
int RunSubmitTool(const TCHAR* Commandline);
UE::Tasks::TTask<TUniquePtr<FModelInterface>> SyncConfigAndInitializeModelInterface();
FString GetUserPrefsPath();
