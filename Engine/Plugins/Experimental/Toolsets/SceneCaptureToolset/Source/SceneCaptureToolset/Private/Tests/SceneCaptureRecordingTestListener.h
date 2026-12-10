// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "CoreTypes.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "SceneCaptureRecordingTestListener.generated.h"

/** Counts OnCompleted broadcasts, so recording tests can assert a result completed exactly once, and runs OnCompleted. */
UCLASS(Transient)
class USceneCaptureRecordingTestListener : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void OnResultCompleted(UAsyncFunctionResult* Result)
	{
		++CompletedCount;
		if (OnCompleted)
		{
			OnCompleted();
		}
	}

	int32 CompletedCount = 0;
	/** Run inside the broadcast, as a listener's own code would be. */
	TFunction<void()> OnCompleted;
};
