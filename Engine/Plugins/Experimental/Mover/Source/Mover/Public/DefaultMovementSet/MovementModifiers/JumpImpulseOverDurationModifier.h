// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "JumpImpulseOverDurationModifier.generated.h"

#define UE_API MOVER_API

/** Per-activation state for UJumpImpulseOverDurationModifierLogic. */
USTRUCT(BlueprintType)
struct FJumpImpulseOverDurationModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FJumpImpulseOverDurationModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FJumpImpulseOverDurationModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** Units per second, along the simulation's up direction. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	float UpwardsSpeed = 0.0f;
};

template<>
struct TStructOpsTypeTraits<FJumpImpulseOverDurationModifierData> : public TStructOpsTypeTraitsBase2<FJumpImpulseOverDurationModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Jump Impulse Over Duration, as an instanced movement modifier: holds the actor's upward speed for the activation's duration, keeping
 * its other velocity and adding the velocity of the base it's leaving. Counterpart of FLayeredMove_JumpImpulseOverDuration. Only
 * supports EMoveMixMode::OverrideVelocity. For a one-time impulse, use FJumpImpulseEffect.
 */
UCLASS(MinimalAPI, Blueprintable)
class UJumpImpulseOverDurationModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API UJumpImpulseOverDurationModifierLogic();

	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;
};

#undef UE_API
