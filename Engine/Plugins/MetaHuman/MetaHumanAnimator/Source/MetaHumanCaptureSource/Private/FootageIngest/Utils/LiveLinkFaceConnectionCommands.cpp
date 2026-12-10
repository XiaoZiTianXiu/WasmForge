// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commands/LiveLinkFaceConnectionCommands.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS
const FString FStartCaptureCommandArgs::CommandName = TEXT("StartCapture");

FStartCaptureCommandArgs::FStartCaptureCommandArgs(FString InSlateName,
												   uint16 InTakeNumber,
												   TOptional<FString> InSubject,
												   TOptional<FString> InScenario,
												   TOptional<TArray<FString>> InTags)
	: FBaseCommandArgs(CommandName)
	, SlateName(MoveTemp(InSlateName))
	, TakeNumber(InTakeNumber)
	, Subject(MoveTemp(InSubject))
	, Scenario(MoveTemp(InScenario))
	, Tags(MoveTemp(InTags))
{
}

const FString FStopCaptureCommandArgs::CommandName = TEXT("StopCapture");

FStopCaptureCommandArgs::FStopCaptureCommandArgs(bool bInShouldFetchTake)
	: FBaseCommandArgs(CommandName)
	, bShouldFetchTake(bInShouldFetchTake)
{
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS
