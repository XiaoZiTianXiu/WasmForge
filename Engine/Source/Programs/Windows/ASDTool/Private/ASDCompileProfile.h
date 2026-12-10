// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace ASDTool
{

//--------------------------------------------------------------------------------------------------
// ASD compile profile
//
// Per-project filter on which (adapter family, driver version) combinations get a PSDB. Loaded
// from a JSON file (default location: <ProjectDir>/Build/Windows/ASDCompileProfiles.json); see
// that file for the on-disk shape.
//
// Rules enforced during load:
//   - Each axis is independently in Supported OR Excluded mode, never both. Both on the same
//     axis is a validation error. Both omitted = no filter on that axis.
//   - "Latest" in SupportedDriverVersions resolves to the newest driver folder per IHV.
//   - "LocalAdapter": true short-circuits other filters and reuses the -LocalAdapter behavior.
//   - "Enabled": false means the profile compiles nothing; the caller exits cleanly.
//--------------------------------------------------------------------------------------------------

enum class EASDAxisMode : uint8
{
	NoFilter,
	Supported,
	Excluded,
};

struct FASDCompileProfile
{
	FString      Name;
	FString      Description;
	bool         bEnabled = true;
	bool         bLocalAdapter = false;

	EASDAxisMode AdapterFamilyMode = EASDAxisMode::NoFilter;
	TArray<FString> AdapterFamilyList;    // Either supported or excluded per AdapterFamilyMode

	EASDAxisMode DriverVersionMode = EASDAxisMode::NoFilter;
	TArray<FString> DriverVersionList;    // Either supported or excluded per DriverVersionMode
};

/** Result of LoadCompileProfile. Every value tells the caller exactly what to do next. */
enum class EASDLoadProfileResult : uint8
{
	NoProfileFile,   // No -CompileProfileFile given; caller continues without a profile.
	Loaded,          // Profile loaded; OutProfile is set and ready for the filter step.
	LocalAdapter,    // Profile is a LocalAdapter shortcut; caller should flip bLocalAdapter and skip filter.
	Disabled,        // Profile exists but is disabled (Enabled=false); caller should exit cleanly.
	Error,           // Load/resolve/validation error; already logged. Caller should exit with failure.
};

/** Load a compile-profile JSON, resolve the named profile, and tell the caller what to do.
 *  Logs progress/errors on LogASDTool. OutProfile is only populated for the Loaded result. */
EASDLoadProfileResult LoadCompileProfile(
	const FString& ProfileFilePath,
	const FString& RequestedProfileName,
	TOptional<FASDCompileProfile>& OutProfile);

} // namespace ASDTool
