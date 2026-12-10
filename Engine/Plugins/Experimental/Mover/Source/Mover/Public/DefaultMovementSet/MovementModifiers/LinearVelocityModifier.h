// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "LinearVelocityModifier.generated.h"

#define UE_API MOVER_API

/** The space FLinearVelocityModifierData::Velocity is expressed in. */
UENUM(BlueprintType)
enum class ELinearVelocityModifierSpace : uint8
{
	/** World space. */
	World,
	/** Relative to the actor's orientation when the modifier starts. Converted to world space on the first substep it moves the actor. */
	RelativeAtStart,
	/** Relative to the actor's current orientation, so the velocity turns with the actor. */
	AlwaysRelative,
};

/** Per-activation state for ULinearVelocityModifierLogic. */
USTRUCT(BlueprintType)
struct FLinearVelocityModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FLinearVelocityModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** Units per second, in VelocitySpace. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	ELinearVelocityModifierSpace VelocitySpace = ELinearVelocityModifierSpace::World;
};

template<>
struct TStructOpsTypeTraits<FLinearVelocityModifierData> : public TStructOpsTypeTraitsBase2<FLinearVelocityModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Linear Velocity, as an instanced movement modifier: induces a straight-line velocity on the actor for the activation's duration.
 * Counterpart of the ULinearVelocityMoveLogic layered move. Unlike the layered move's, its finish velocity is applied before the
 * movement mode's move rather than replacing the mixed result, so the mode carries on from it.
 */
UCLASS(MinimalAPI, Blueprintable)
class ULinearVelocityModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API ULinearVelocityModifierLogic();

	virtual bool SupportsAsync() const override { return true; }

	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;
};

#undef UE_API
