// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Modes/ChaosFlyingMode.h"

#include "ChaosMover/Character/Executors/ChaosCharacterAirExecutor.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Character/Sources/ChaosCharacterFlyingSource.h"
#include "MoverComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosFlyingMode)

UChaosFlyingMode::UChaosFlyingMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSupportsAsync = true;

	GameplayTags.AddTag(Mover_IsInAir);
	GameplayTags.AddTag(Mover_IsFlying);

	SharedSettingsClasses.Add(USharedChaosCharacterMovementSettings::StaticClass());
	MoveSource   = CreateDefaultSubobject<UChaosCharacterFlyingSource>(TEXT("FlyingSource"));
	MoveExecutor = CreateDefaultSubobject<UChaosCharacterAirExecutor>(TEXT("AirExecutor"));
}
