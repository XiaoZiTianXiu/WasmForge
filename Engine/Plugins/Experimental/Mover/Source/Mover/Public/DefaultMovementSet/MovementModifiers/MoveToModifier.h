// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "MoveToModifier.generated.h"

#define UE_API MOVER_API

class AActor;
class UCurveFloat;
class UCurveVector;

/** Per-activation state for UMoveToModifierLogic. */
USTRUCT(BlueprintType)
struct FMoveToModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FMoveToModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FMoveToModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;
	UE_API virtual void AddReferencedObjects(FReferenceCollector& Collector) const override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** Where the path starts. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FVector StartLocation = FVector::ZeroVector;

	/** Where the path ends, reached when the activation's duration is up. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FVector TargetLocation = FVector::ZeroVector;

	/** If true, limits the speed to what the path itself needs, so the actor doesn't rush to catch up after being blocked. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	bool bRestrictSpeedToExpected = false;

	/** Optional offset from the straight path, in the path's facing space (yaw only), sampled at the move fraction. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<UCurveVector> PathOffsetCurve;

	/** Optional mapping from the elapsed fraction of the duration to the fraction of the path covered. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<UCurveFloat> TimeMappingCurve;
};

template<>
struct TStructOpsTypeTraits<FMoveToModifierData> : public TStructOpsTypeTraitsBase2<FMoveToModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Move To, as an instanced movement modifier: moves the actor from StartLocation to TargetLocation over the activation's duration.
 * Counterpart of FLayeredMove_MoveTo. Each substep aims at the point the path reaches at the substep's start, as the layered move does.
 * Reads curves, so it stays on the game thread.
 */
UCLASS(MinimalAPI, Blueprintable)
class UMoveToModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API UMoveToModifierLogic();

	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;

protected:
	/** Where the path puts the actor at MoveFraction, including the path offset. */
	static UE_API FVector GetPathLocation(const FMoveToModifierData& Data, float MoveFraction);

	/** How far along the path the actor should be at SimTimeMs, after the time mapping curve. */
	static UE_API float GetMoveFraction(const FMoveToModifierData& Data, double SimTimeMs);
};

/** Per-activation state for UMoveToDynamicModifierLogic. */
USTRUCT(BlueprintType)
struct FMoveToDynamicModifierData : public FMoveToModifierData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FMoveToDynamicModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;
	UE_API virtual void AddReferencedObjects(FReferenceCollector& Collector) const override;

	/** Optional actor to move to. While set, TargetLocation follows it every substep. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<AActor> LocationActor;
};

template<>
struct TStructOpsTypeTraits<FMoveToDynamicModifierData> : public TStructOpsTypeTraitsBase2<FMoveToDynamicModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Move To Dynamic, as an instanced movement modifier: Move To with a target that can move, either by changing the activation's
 * TargetLocation or by following LocationActor. Counterpart of FLayeredMove_MoveToDynamic.
 */
UCLASS(MinimalAPI, Blueprintable)
class UMoveToDynamicModifierLogic : public UMoveToModifierLogic
{
	GENERATED_BODY()

public:
	UE_API UMoveToDynamicModifierLogic();

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
};

#undef UE_API
