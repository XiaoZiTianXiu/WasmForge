// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/TrajectoryTypes.h"
#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "TransformTrajectoryModifier.generated.h"

#define UE_API MOVER_API

/** Per-activation state for UTransformTrajectoryModifierLogic. */
USTRUCT(BlueprintType)
struct FTransformTrajectoryModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FTransformTrajectoryModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FTransformTrajectoryModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/**
	 * The path to follow, in world space. Sample times are seconds from the start of the activation, so history samples (time < 0) are
	 * never reached. Times past the last sample clamp to it, holding the actor at the end of the path. A negative DurationMs is replaced
	 * by the trajectory's length on activation.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FTransformTrajectory Trajectory;

	/**
	 * If true the velocity aims at where the trajectory puts the actor by the end of the substep, so displacement lost to a collision or
	 * to another move is recovered over the following substeps and the actor ends up on the path.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	bool bCorrectDrift = true;
};

template<>
struct TStructOpsTypeTraits<FTransformTrajectoryModifierData> : public TStructOpsTypeTraitsBase2<FTransformTrajectoryModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Transform Trajectory, as an instanced movement modifier: drives the actor along a pre-planned path of transforms, by sampling it at
 * the start and end of each substep and turning the difference into linear and angular velocity. Counterpart of
 * FLayeredMove_TransformTrajectory.
 */
UCLASS(MinimalAPI, Blueprintable)
class UTransformTrajectoryModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API UTransformTrajectoryModifierLogic();

	virtual bool SupportsAsync() const override { return true; }

	UE_API virtual void OnActivated(const FInstancedMovementModifierActivatedParams& Params) override;
	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;
};

#undef UE_API
