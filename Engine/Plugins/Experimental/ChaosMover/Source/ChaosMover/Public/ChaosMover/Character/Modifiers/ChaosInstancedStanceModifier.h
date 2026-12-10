// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementModifierLogic.h"
#include "Chaos/ParticleHandleFwd.h"
#include "DefaultMovementSet/MovementModifiers/StanceModifier.h"

#include "ChaosInstancedStanceModifier.generated.h"

namespace Chaos
{
	class FCapsule;
}

/** Per-activation state for UChaosStanceModifierLogic. */
USTRUCT(BlueprintType)
struct FChaosStanceModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FChaosStanceModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	CHAOSMOVER_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	CHAOSMOVER_API virtual void NetSerialize(FArchive& Ar) override;

	/** The stance currently applied by this activation. Invalid until the activation has applied its stance. */
	UPROPERTY(VisibleAnywhere, Category = Parameters)
	EStanceMode ActiveStance = EStanceMode::Invalid;

	/** Whether to cancel the modifier when the movement mode changes */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters)
	bool bCancelOnModeChange = false;

	/** Height of the modified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	float ModifiedCapsuleHalfHeight = 60.0f;

	/** Radius of the modified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	float ModifiedCapsuleRadius = 30.0f;

	/** Ground clearance of the modified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	float ModifiedCapsuleGroundClearance = 10.0f;

	/** Height of the default unmodified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	float DefaultCapsuleHalfHeight = 80.0f;

	/** Radius of the default unmodified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	float DefaultCapsuleRadius = 30.0f;

	/** Ground clearance of the default unmodified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	float DefaultCapsuleGroundClearance = 10.0f;

	/** Override Max Speed */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s"))
	TOptional<float> MaxSpeedOverride;

	/** Override Acceleration */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s^2"))
	TOptional<float> AccelerationOverride;

	/** The movement mode when the stance was applied, used to detect mode changes */
	UPROPERTY(VisibleAnywhere, Category = Parameters)
	FName CurrentModeName = NAME_None;
};

template<>
struct TStructOpsTypeTraits<FChaosStanceModifierData> : public TStructOpsTypeTraitsBase2<FChaosStanceModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Stances for ChaosMover characters, as an instanced movement modifier: resizes the physics capsule and overrides the
 * character's max speed and acceleration while crouched. Instanced counterpart of FChaosStanceModifier, with the same
 * behavior; the per-activation parameters live in FChaosStanceModifierData. Runs on the physics thread.
 */
UCLASS(MinimalAPI)
class UChaosStanceModifierLogic : public UMovementModifierLogic
{
	GENERATED_BODY()

public:
	CHAOSMOVER_API UChaosStanceModifierLogic();

	virtual bool SupportsAsync() const override { return true; }

	CHAOSMOVER_API virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override;

	CHAOSMOVER_API virtual void OnActivated(const FInstancedMovementModifierActivatedParams& Params) override;
	CHAOSMOVER_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;
	CHAOSMOVER_API virtual void OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) override;

protected:
	/** Applies NewStance to the simulation's physics capsule and character mode, and fires an FStanceModifiedEventData. */
	CHAOSMOVER_API virtual void UpdateStance(const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, FName MovementMode, FChaosStanceModifierData& Data, EStanceMode NewStance) const;

	CHAOSMOVER_API static void UpdateCapsule(Chaos::FPBDRigidParticleHandle* ParticleHandle, float NewRadius, float NewHalfHeight, float NewGroundClearance, float TargetHeight);
	CHAOSMOVER_API static const Chaos::FCapsule* GetCapsule(Chaos::FPBDRigidParticleHandle* ParticleHandle);
};
