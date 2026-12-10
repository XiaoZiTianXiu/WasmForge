// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Variables/UAFNativeInputVariables.h"

#include "InputVariableContextTestStructs.generated.h"

// Native shared variable struct whose members are all Input variables
USTRUCT()
struct FUAFTestNativeInputVariables : public FUAFNativeInputVariablesBase
{
	GENERATED_BODY()

	UPROPERTY()
	float InputFloat = 3.0f;

	UPROPERTY()
	bool bInputBool = true;
};

// Native shared variable struct without the Input base, so its members stay Internal
USTRUCT()
struct FUAFTestNativeInternalVariables
{
	GENERATED_BODY()

	UPROPERTY()
	float InternalFloat = 1.0f;
};
