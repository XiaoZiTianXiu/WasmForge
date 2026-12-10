// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Variables/UAFNativeInputVariables.h"
#include "NativeInputVariableTestTypes.generated.h"

// Native shared variable struct whose members are Input variables
USTRUCT(BlueprintType)
struct FUAFTestNativeInputSharedVariables : public FUAFNativeInputVariablesBase
{
	GENERATED_BODY()

	UPROPERTY()
	float NativeInput = 4.0f;
};

// Native shared variable struct whose members stay Internal
USTRUCT()
struct FUAFTestNativeInternalSharedVariables
{
	GENERATED_BODY()

	UPROPERTY()
	float NativeInternal = 2.0f;
};
