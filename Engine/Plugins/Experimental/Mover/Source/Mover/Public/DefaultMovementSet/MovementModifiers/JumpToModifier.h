// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "JumpToModifier.generated.h"

#define UE_API MOVER_API

class UCurveFloat;
class UCurveVector;

/** Per-activation state for UJumpToModifierLogic. */
USTRUCT(BlueprintType)
struct FJumpToModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FJumpToModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FJumpToModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;
	UE_API virtual void AddReferencedObjects(FReferenceCollector& Collector) const override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** Horizontal distance the jump covers over the activation's duration. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	float JumpDistance = -1.0f;

	/** Peak height of the jump. If negative, the path offset's Z is used as it is. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	float JumpHeight = -1.0f;

	/** If true the jump heads the way the actor faces, each substep, instead of along JumpRotation. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	bool bUseActorRotation = true;

	/** Direction to jump in when bUseActorRotation is false. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FRotator JumpRotation = FRotator::ZeroRotator;

	/** Optional offset from the straight path, in the jump's facing space. Replaces the default parabola. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<UCurveVector> PathOffsetCurve;

	/** Optional mapping from the elapsed fraction of the duration to the fraction of the jump covered. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<UCurveFloat> TimeMappingCurve;
};

template<>
struct TStructOpsTypeTraits<FJumpToModifierData> : public TStructOpsTypeTraitsBase2<FJumpToModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Jump To, as an instanced movement modifier: moves the actor along a jump of the given distance and height over the activation's
 * duration. Counterpart of FLayeredMove_JumpTo, for actors whose up direction is Z. With a UMoverComponent using
 * UCommonLegacyMovementSettings, it prefers the air movement mode on its first substep, as the layered move does. Reads curves and the
 * component, so it stays on the game thread.
 *
 * Unlike the layered move, each substep advances the jump by the substep's share of the duration, so the jump takes the activation's
 * duration whatever it is. The layered move advances by the substep's length in seconds, which only matches a one-second duration.
 */
UCLASS(MinimalAPI, Blueprintable)
class UJumpToModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API UJumpToModifierLogic();

	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;

protected:
	/** Where the jump puts the actor at MoveFraction, relative to where it started. */
	static UE_API FVector GetRelativeLocation(const FJumpToModifierData& Data, float MoveFraction, const FRotator& Rotation);
};

#undef UE_API
