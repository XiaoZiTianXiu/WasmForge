// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace ASDTool
{

//--------------------------------------------------------------------------------------------------
// Process execution
//--------------------------------------------------------------------------------------------------

/** Run a process and capture stdout. Returns exit code.
 *  If bLogOutput is true, logs lines in real-time with progress-line (\r) handling. */
int32 RunProcess(const FString& ExePath, const FString& Args, FString& OutOutput, bool bLogOutput = false);

//--------------------------------------------------------------------------------------------------
// AgilitySDK path helpers
//
// AGILITY_SDK_VERSION_STRING is injected by ASDTool.Build.cs from AgilitySDK.DefaultVersion,
// keeping it in sync with the rest of the engine without hardcoding the version here.
//--------------------------------------------------------------------------------------------------

/** Returns the absolute path to a named file in the AgilitySDK x64 binaries directory, or empty
 *  string if not found. Used for D3D12StateObjectCompiler.exe / .dll and for D3D12Core.dll when
 *  loaded directly (e.g. FSODBFactory::Initialize) bypassing the D3D12SDKPath export. */
FString FindAgilitySDKFile(const FString& Filename);

} // namespace ASDTool
