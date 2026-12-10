// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/InstantMovementEffects/VelocityEffects.h"
#include "MoveLibrary/MovementUtilsTypes.h"
#include "MoveProposerSettings.generated.h"

#define UE_API MOVER_API

class UCurveFloat;
class UCurveVector;
struct FInstancedMovementModifierDeactivatedParams;
struct FMoverSimContext;

/**
 * Settings for a modifier that proposes a move the way a layered move does: how the move mixes, its priority and the velocity left
 * behind when the activation ends. Meant to be a member of the modifier's instanced data. The logic reports Priority from
 * IMoveProposer::GetMovePriority and calls UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect from OnDeactivated.
 */
USTRUCT(BlueprintType)
struct FMoveProposerSettings
{
	GENERATED_BODY()

	UE_API bool operator==(const FMoveProposerSettings& Other) const;
	bool operator!=(const FMoveProposerSettings& Other) const { return !(*this == Other); }
	UE_API void NetSerialize(FArchive& Ar);

	/** How the move combines with the other moves. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	EMoveMixMode MixMode = EMoveMixMode::AdditiveVelocity;

	/** Resolves conflicting override moves: the highest wins, then the earliest to start. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	uint8 Priority = 0;

	/** What happens to the actor's velocity when the modifier ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMovementModifierFinishVelocitySettings FinishVelocitySettings;
};

namespace UE::Mover::MoveProposerUtils
{
	/**
	 * Applies Settings' finish velocity before the movement mode's move in the deactivating substep, so the mode carries on from it.
	 * Does nothing for MaintainVelocity, or when the activation was dropped by applying state: that state already has the velocity.
	 */
	UE_API void QueueFinishVelocityEffect(const FInstancedMovementModifierDeactivatedParams& Params, const FMoveProposerSettings& Settings);

	/** The simulation's up direction, which every backend sets before each tick, or world up without a simulation. */
	UE_API FVector GetUpDirection(const FMoverSimContext& SimContext);

	/** Samples Curve with Fraction in [0, 1] mapped onto the curve's time range. */
	UE_API float EvaluateCurveAtFraction(const UCurveFloat& Curve, float Fraction);
	UE_API FVector EvaluateCurveAtFraction(const UCurveVector& Curve, float Fraction);
}

#undef UE_API
