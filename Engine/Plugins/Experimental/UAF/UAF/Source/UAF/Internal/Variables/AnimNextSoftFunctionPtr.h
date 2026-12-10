// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/SoftObjectPtr.h"
#include "AnimNextSoftFunctionPtr.generated.h"

/** Struct wrapper around TSoftObjectPtr<UFunction>, used to allow RigVM support */
USTRUCT()
struct FAnimNextSoftFunctionPtr
{
	GENERATED_BODY()

	UPROPERTY()
	TSoftObjectPtr<UFunction> SoftObjectPtr;
};
