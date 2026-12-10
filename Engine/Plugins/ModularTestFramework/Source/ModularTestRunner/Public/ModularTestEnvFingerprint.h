// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

class FConfigFile;

namespace UE::MTF
{
	// One line per reported key of a reported section: sections named in WatchedSections or ending in
	// "DeveloperSettings" (per-user UDeveloperSettings classes routinely alter PIE behavior). Editor-rewritten
	// sections report only an allowlisted key subset, so a missing line does not prove the section is default.
	// BaselineConfig (the default hierarchy the user layer overrides) filters values that merely echo defaults.
	MODULARTESTRUNNER_API TArray<FString> BuildConfigFingerprintLines(const FConfigFile& UserConfig, const FConfigFile* BaselineConfig, TConstArrayView<FString> WatchedSections);

	// Logs machine-local overrides that can skew a run: user-layer editor and engine config plus ConsoleVariables.ini
	// startup cvars, closing with an order-independent digest so two runs' environments compare at a glance.
	MODULARTESTRUNNER_API void LogEnvironmentFingerprint();
}

#endif // WITH_MODULAR_TEST_RUNNER
