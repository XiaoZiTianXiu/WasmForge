// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "AudioAnalysisSubsystemTestListener.generated.h"

class UAsyncFunctionResult;

/** Lets Audio.Editor.AudioAnalysisSubsystem bind code to a result's OnCompleted, which only takes UFUNCTIONs. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UAudioAnalysisSubsystemTestListener : public UObject
{
	GENERATED_BODY()

public:
	TFunction<void(UAsyncFunctionResult*)> OnCompletedFunction;

	UFUNCTION()
	void HandleCompleted(UAsyncFunctionResult* Result)
	{
		if (OnCompletedFunction)
		{
			OnCompletedFunction(Result);
		}
	}
};
