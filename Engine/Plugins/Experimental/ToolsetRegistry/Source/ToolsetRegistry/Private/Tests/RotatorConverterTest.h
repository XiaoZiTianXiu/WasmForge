// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Rotator.h"

#include "RotatorConverterTest.generated.h"

USTRUCT(BlueprintType)
struct FRotatorConverterTest
{
	GENERATED_BODY()
public:
	UPROPERTY()
	FRotator TestRotator = FRotator::ZeroRotator;

	UPROPERTY()
	TOptional<FRotator> TestOptionalRotator;
};
