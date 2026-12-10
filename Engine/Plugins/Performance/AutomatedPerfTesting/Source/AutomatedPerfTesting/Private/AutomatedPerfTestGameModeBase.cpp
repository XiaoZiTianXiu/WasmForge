// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutomatedPerfTestGameModeBase.h"
#include "AutomatedPerfTesting.h"
#include "Logging/StructuredLog.h"

void AAutomatedPerfTestGameModeBase::SetupTest_Implementation()
{
	UE_LOGFMT(LogAutomatedPerfTest, Log, "AutomatedPerfTestGameModeBase SetupTest");
}

void AAutomatedPerfTestGameModeBase::TeardownTest_Implementation()
{
	UE_LOGFMT(LogAutomatedPerfTest, Log, "AutomatedPerfTestGameModeBase TeardownTest");
}

void AAutomatedPerfTestGameModeBase::RunTest_Implementation()
{
	UE_LOGFMT(LogAutomatedPerfTest, Log, "AutomatedPerfTestGameModeBase RunTest");
}

void AAutomatedPerfTestGameModeBase::Exit_Implementation()
{
	UE_LOGFMT(LogAutomatedPerfTest, Log, "AutomatedPerfTestGameModeBase Exit");
}