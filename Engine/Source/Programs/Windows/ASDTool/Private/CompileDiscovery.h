// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace ASDTool
{

//--------------------------------------------------------------------------------------------------
// Discovery types. Populated by running D3D12StateObjectCompiler.exe in list-mode; consumed by
// BuildCompileJobsForFamily and the profile filter in SetupCompileJobs.cpp.
//--------------------------------------------------------------------------------------------------

struct FAdapterFamily
{
	FString Name;              // e.g. "AMD_NAVI31:gfx1100"
	FString CompilerVersion;   // e.g. "32.0.23027.2005"
	TArray<uint64> ABIVersions;
};

struct FCompilerPlugin
{
	FString DllPath;
	FString IHVName;           // e.g. "AMD"
	FString CompilerVersion;   // folder name, e.g. "32.0.23027.2005"
	TArray<FAdapterFamily> Families;
};

struct FLocalAdapterInfo
{
	FString FamilyName;
	uint64 MinABIVersion = 0;
	uint64 MaxABIVersion = 0;
};

//--------------------------------------------------------------------------------------------------
// Plugin + adapter discovery. Functions log on LogASDTool, return 0 on success.
//--------------------------------------------------------------------------------------------------

/** Find plugin DLLs and enumerate adapter families + ABI versions for each. Logs a one-line
 *  summary; use LogDiscoveredPlugins for the per-family breakdown. */
int32 DiscoverAndEnumeratePlugins(
	const FString& PluginDir,
	TArray<FCompilerPlugin>& OutPlugins,
	int32& OutTotalFamilies);

/** Verbose breakdown of every plugin/family/ABI; for -ListOnly. */
void LogDiscoveredPlugins(const TArray<FCompilerPlugin>& Plugins);

/** Query installed GPUs via `list --adapters` and log the ABI range for each match. */
int32 EnumerateAndLogLocalAdapters(TArray<FLocalAdapterInfo>& OutAdapters);

} // namespace ASDTool
