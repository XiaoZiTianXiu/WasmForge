// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Modes/ChaosFallingMode.h"

#include "ChaosMover/Character/Executors/ChaosCharacterAirExecutor.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Character/Sources/ChaosCharacterAirSource.h"
#include "ChaosMover/Character/Transitions/ChaosCharacterLandingCheck.h"
#include "MoverComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosFallingMode)

UChaosFallingMode::UChaosFallingMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSupportsAsync = true;

	GameplayTags.AddTag(Mover_IsInAir);
	GameplayTags.AddTag(Mover_IsFalling);
	GameplayTags.AddTag(Mover_SkipVerticalAnimRootMotion);

	SharedSettingsClasses.Add(USharedChaosCharacterMovementSettings::StaticClass());
	MoveSource   = CreateDefaultSubobject<UChaosCharacterAirSource>(TEXT("AirSource"));
	MoveExecutor = CreateDefaultSubobject<UChaosCharacterAirExecutor>(TEXT("AirExecutor"));

	Transitions.Add(CreateDefaultSubobject<UChaosCharacterLandingCheck>(TEXT("DefaultLandingCheck")));
}

void UChaosFallingMode::OnRegistered(const FName ModeName, const FMoverSimContext& SimContext)
{
	Super::OnRegistered(ModeName, SimContext);

	TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = GetMoverComponent()->FindSharedSettings<USharedChaosCharacterMovementSettings>();
	if (SharedSettingsPtr)
	{
		SharedSettingsWeakPtr = TWeakObjectPtr<const USharedChaosCharacterMovementSettings>(SharedSettingsPtr);
	}
}

void UChaosFallingMode::UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const
{
	if (IChaosCharacterConstraintInterface* ConstraintInterface = Cast<IChaosCharacterConstraintInterface>(MoveExecutor))
	{
		ConstraintInterface->UpdateConstraintSettings(ConstraintSettings);
	}
}

float UChaosFallingMode::GetTargetHeight() const
{
	if (const IChaosCharacterConstraintInterface* ConstraintInterface = Cast<IChaosCharacterConstraintInterface>(MoveExecutor))
	{
		return ConstraintInterface->GetTargetHeight();
	}
	return 95.0f;
}

float UChaosFallingMode::GetGroundQueryRadius() const
{
	if (const IChaosCharacterFloorInterface* FloorInterface = Cast<IChaosCharacterFloorInterface>(MoveExecutor))
	{
		return FloorInterface->GetGroundQueryRadius();
	}
	return 30.0f;
}

float UChaosFallingMode::GetMaxWalkSlopeCosine() const
{
	if (const IChaosCharacterFloorInterface* FloorInterface = Cast<IChaosCharacterFloorInterface>(MoveExecutor))
	{
		return FloorInterface->GetMaxWalkSlopeCosine();
	}
	return 0.707f;
}

bool UChaosFallingMode::ShouldCharacterRemainUpright() const
{
	if (const IChaosCharacterOrientationInterface* OrientationInterface = Cast<IChaosCharacterOrientationInterface>(MoveExecutor))
	{
		return OrientationInterface->ShouldCharacterRemainUpright();
	}
	return true;
}
