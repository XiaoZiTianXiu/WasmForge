// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "MTFWireReply.generated.h"

UENUM()
enum class EMTFRemoteFailureSeverity : uint8
{
	Assert,
	Require,
};

USTRUCT()
struct FMTFRemoteFailure
{
	GENERATED_BODY()

	UPROPERTY()
	EMTFRemoteFailureSeverity Severity = EMTFRemoteFailureSeverity::Assert;

	UPROPERTY()
	FString File;

	UPROPERTY()
	int32 Line = 0;

	UPROPERTY()
	FString FormattedMessage;
};

// Public so RunInlineAsync's TFuture<FMTFOpReplyResult> return type is visible to authors
// in inline template instantiations. MarshalledReturn is the raw reply payload; the calling
// template unmarshals it into the lambda's declared TResult.
struct FMTFOpReplyResult
{
	bool bSucceeded = false;

	// True when ErrorText comes from a worker confirmed dead (exit code classified), not a transient wire race; callers should fail fast rather than retry.
	bool bWorkerConfirmedDead = false;

	FString ErrorText;
	TArray<uint8> MarshalledReturn;
	TArray<FMTFRemoteFailure> Failures;
};
