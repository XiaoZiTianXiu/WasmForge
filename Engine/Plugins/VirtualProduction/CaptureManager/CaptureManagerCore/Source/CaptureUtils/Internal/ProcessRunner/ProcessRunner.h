// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/ValueOrError.h"

namespace UE::CaptureManager
{

class FStopToken;

enum class EProcessRunnerError : int32
{
	PipeCreationFailed,
	LaunchFailed,
	Timeout,
	Canceled,
	FailedToGetReturnCode,
	ExitedWithError
};

using FProcessRunnerResult = TValueOrError<TArray<uint8>, EProcessRunnerError>;

class UE_INTERNAL CAPTUREUTILS_API FProcessRunner
{
public:
	static FProcessRunnerResult Run(
		const FString& InProcessPath, 
		const FString& InProcessArguments, 
		const FStopToken* InStopToken = nullptr, 
		const TOptional<int32> InTimeoutSeconds = TOptional<int32>());

private:
	static TArray<uint8> ReadPipe(void* InPipe);
	static TArray<uint8> DrainPipe(void* InPipe);
};

}
