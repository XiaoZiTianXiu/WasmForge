// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"
#include "AnimGenOfflineMovementSource.generated.h"

UENUM(BlueprintType)
enum class EAnimGenOfflineMovementSource : uint8
{
	GeneratedAnimation UMETA(DisplayName="Generated Animation"),
	Sequencer UMETA(DisplayName="Sequencer")
};
