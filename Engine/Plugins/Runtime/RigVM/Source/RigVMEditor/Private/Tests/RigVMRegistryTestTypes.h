// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigVMRegistryTestTypes.generated.h"

/**
 * Registered with the RigVM registry by the type-index test alone, so removing it from the registry and adding it back disturbs
 * no template or asset. An engine struct would do (FVector was used before), but removing one of those clears its permutations on
 * every template in the shared editor registry for the rest of the session.
 */
USTRUCT()
struct FRigVMRegistryTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	float Value = 0.0f;
};
