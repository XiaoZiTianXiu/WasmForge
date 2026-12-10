// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "ControlRigReduceKeysType.generated.h"

/** How keys are processed after baking / loading animation onto a Control Rig section. */
UENUM(BlueprintType)
enum class EControlRigReduceKeysType : uint8
{
	/** Keep all keys as they were generated. */
	None UMETA(DisplayName = "None"),
	/** Run the Smart Reduce filter using the Smart Reduce parameters. */
	SmartReduce UMETA(DisplayName = "Smart Reduce"),
	/** Resample keys at a fixed display-frame interval */
	Bake UMETA(DisplayName = "Bake"),
};
