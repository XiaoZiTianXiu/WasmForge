// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "MultiJumpModifier.generated.h"

#define UE_API MOVER_API

struct FMoverDefaultSyncState;

/** Per-activation state for UMultiJumpModifierLogic. */
USTRUCT(BlueprintType)
struct FMultiJumpModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FMultiJumpModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FMultiJumpModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** How many jumps the actor can make in the air. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover, meta = (ClampMin = "1", UIMin = "1"))
	int32 MaximumInAirJumps = 1;

	/** Units per second, along the simulation's up direction. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s"))
	float UpwardsSpeed = 800.0f;

	/** In-air jumps left. Set to MaximumInAirJumps on the activation's first substep. */
	UPROPERTY(BlueprintReadOnly, Category = Mover)
	int32 JumpsInAirRemaining = -1;

	/** Sim time of the last jump, so a fully refunded substep's re-run proposes that jump again. Negative before the first jump. */
	UPROPERTY(BlueprintReadOnly, Category = Mover)
	double TimeOfLastJumpMs = -1.0;

	/** Server frame of the last jump. Every substep of a frame sees its input command, so this keeps one press to one jump. */
	UPROPERTY(BlueprintReadOnly, Category = Mover)
	int32 FrameOfLastJump = INDEX_NONE;
};

template<>
struct TStructOpsTypeTraits<FMultiJumpModifierData> : public TStructOpsTypeTraitsBase2<FMultiJumpModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Multi-Jump, as an instanced movement modifier: jumps when the jump input is just pressed, from a walkable floor on the activation's
 * first substep and then up to MaximumInAirJumps times in the air. Ends on landing or when the in-air jumps run out. Counterpart of
 * FLayeredMove_MultiJump. Reads the floor from the simulation's blackboard (CommonBlackboard::LastFloorResult). With a UMoverComponent
 * using UCommonLegacyMovementSettings, each jump prefers the air movement mode. Reads the movement base, so it stays on the game thread.
 */
UCLASS(MinimalAPI, Blueprintable)
class UMultiJumpModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API UMultiJumpModifierLogic();

	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;

protected:
	/** Proposes the jump, according to the activation's mix mode. */
	UE_API bool PerformJump(FMultiJumpModifierData& Data, const FMoverDefaultSyncState& SyncState, const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const;
};

#undef UE_API
