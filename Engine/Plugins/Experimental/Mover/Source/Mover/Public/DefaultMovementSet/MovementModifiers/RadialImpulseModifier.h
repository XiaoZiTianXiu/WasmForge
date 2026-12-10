// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "RadialImpulseModifier.generated.h"

#define UE_API MOVER_API

class AActor;
class UCurveFloat;

/** Per-activation state for URadialImpulseModifierLogic. */
USTRUCT(BlueprintType)
struct FRadialImpulseModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FRadialImpulseModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FRadialImpulseModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;
	UE_API virtual void AddReferencedObjects(FReferenceCollector& Collector) const override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** World location to push the actor away from or pull it towards. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FVector Location = FVector::ZeroVector;

	/** Optional actor to push away from or pull towards. Overrides Location. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<AActor> LocationActor;

	/** Distance from the location within which the velocity applies. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	float Radius = 1.0f;

	/** Speed applied to an actor in range. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	float Magnitude = 0.0f;

	/** If true the actor is pushed away from the location, otherwise it's pulled towards it. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	bool bIsPush = true;

	/** If true the velocity is kept in the plane perpendicular to the simulation's up direction. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	bool bNoVerticalVelocity = false;

	/** Optional falloff of the magnitude with distance, sampled at distance / Radius in [0, 1]. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<UCurveFloat> DistanceFalloff;

	/** Optional magnitude over the activation's duration, sampled at the elapsed fraction in [0, 1]. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	TObjectPtr<UCurveFloat> MagnitudeOverTime;

	/** If true the velocity points along FixedWorldDirection instead of away from or towards the location. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	bool bUseFixedWorldDirection = false;

	/** Direction of the velocity when bUseFixedWorldDirection is set. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FRotator FixedWorldDirection = FRotator::ZeroRotator;
};

template<>
struct TStructOpsTypeTraits<FRadialImpulseModifierData> : public TStructOpsTypeTraitsBase2<FRadialImpulseModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Radial Impulse, as an instanced movement modifier: pushes the actor away from a location, or pulls it towards it, while it's within
 * the radius. Counterpart of FLayeredMove_RadialImpulse. Reads the location actor and curves, so it stays on the game thread.
 */
UCLASS(MinimalAPI, Blueprintable)
class URadialImpulseModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API URadialImpulseModifierLogic();

	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;
};

#undef UE_API
