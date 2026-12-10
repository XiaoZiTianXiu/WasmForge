// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTestLiveEvents.h"

struct FModularTestLiveStatus
{
	bool bRunning = false;

	// Dispatched, not reported: tests that never report an outcome would otherwise strand progress short of the total.
	// Suite setups and teardowns count as tests throughout: they dispatch, run, take time and can fail like any other.
	int32 CompletedTests = 0;
	int32 ReportedOutcomes = 0;
	int32 TotalTests = 0;

	// Passes already finished. CompletedTests/TotalTests describe the pass in flight, not the whole run.
	int32 CompletedPasses = 0;
	FString CurrentTestPath;
	FString PhaseDisplayName;
	FString SuiteDisplayName;
	double PhaseStartSeconds = 0.0;
	double PhaseBudgetSeconds = 0.0;
	FString DetailText;
	double RunStartSeconds = 0.0;
};

#if WITH_MODULAR_TEST_RUNNER

namespace UE::MTF
{
	MODULARTESTRUNNER_API EModularTestPhaseOutcome MapSuiteSetupOutcome(bool bGateSkipped, bool bTimedOut, bool bHasErrors, bool bShouldSkipTests);
}

#endif // WITH_MODULAR_TEST_RUNNER
