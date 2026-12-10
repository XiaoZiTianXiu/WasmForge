// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InstantMovementEffect.h"
#include "VelocityEffects.generated.h"

#define UE_API MOVER_API

/** What a modifier does to the actor's velocity when it ends. */
UENUM(BlueprintType)
enum class EMovementModifierFinishVelocityMode : uint8
{
	/** Leave the velocity as it is. */
	MaintainVelocity,
	/** Set the velocity to SetVelocity, e.g. zero to stop the actor. */
	SetVelocity,
	/** Clamp the velocity's magnitude to ClampVelocity. */
	ClampVelocity,
};

/**
 * Residual velocity: what a modifier does to the actor's velocity when it ends, whether it finished or was cancelled. Applied as an
 * instant movement effect before the movement mode generates its move in the substep the modifier ends, so the mode carries on from it.
 */
USTRUCT(BlueprintType)
struct FMovementModifierFinishVelocitySettings
{
	GENERATED_BODY()

	UE_API bool operator==(const FMovementModifierFinishVelocitySettings& Other) const;
	UE_API void NetSerialize(FArchive& Ar);

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	EMovementModifierFinishVelocityMode FinishVelocityMode = EMovementModifierFinishVelocityMode::MaintainVelocity;

	/** World-space velocity the actor is given if FinishVelocityMode is SetVelocity. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover, meta = (EditCondition = "FinishVelocityMode == EMovementModifierFinishVelocityMode::SetVelocity", ForceUnits = "cm/s"))
	FVector SetVelocity = FVector::ZeroVector;

	/** Maximum speed the actor is left with if FinishVelocityMode is ClampVelocity. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover, meta = (EditCondition = "FinishVelocityMode == EMovementModifierFinishVelocityMode::ClampVelocity", ClampMin = 0, ForceUnits = "cm/s"))
	float ClampVelocity = 0.0f;
};

/**
 * Applies FMovementModifierFinishVelocitySettings to the actor's velocity. It only reads and writes the sync state, so unlike
 * FApplyVelocityEffect it needs no UMoverComponent, and it applies the same way on async simulations (ChaosMover).
 */
USTRUCT()
struct FMovementModifierFinishVelocityEffect : public FInstantMovementEffect
{
	GENERATED_BODY()

	UE_API virtual bool ApplyMovementEffect(FApplyInstantMovementEffectParams& ApplyEffectParams) override;
	UE_API virtual bool ApplyMovementEffect_Async(FApplyMovementEffectParams_Async& ApplyEffectParams, FMoverSyncState& OutputState) override;
	virtual FInstantMovementEffect* Clone() const override { return new FMovementModifierFinishVelocityEffect(*this); }
	UE_API virtual void NetSerialize(FArchive& Ar) override;
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual FString ToSimpleString() const override;

	UPROPERTY()
	FMovementModifierFinishVelocitySettings Settings;
};

template<>
struct TStructOpsTypeTraits<FMovementModifierFinishVelocityEffect> : public TStructOpsTypeTraitsBase2<FMovementModifierFinishVelocityEffect>
{
	enum
	{
		WithCopy = true
	};
};

#undef UE_API
