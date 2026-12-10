// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Reflected helper types for the UAFCov_Chooser* coverage tests.

#pragma once

#include "UObject/ObjectMacros.h"
#include "GameplayTagContainer.h"
#include "UAFChooserTestTypes.generated.h"

// Stand-in for a gait enum (E_Character Gait in GASP).
UENUM()
enum class EUAFGait : uint8
{
	Walk,
	Run,
	Sprint,
};

// Struct context parameter for chooser columns that have no UAF variable parameter (Gameplay Tag columns).
USTRUCT()
struct FUAFChooserContext
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTagContainer Tags;
};
