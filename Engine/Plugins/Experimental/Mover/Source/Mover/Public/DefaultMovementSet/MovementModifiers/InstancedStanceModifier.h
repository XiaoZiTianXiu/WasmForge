// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementModifierLogic.h"
#include "DefaultMovementSet/MovementModifiers/StanceModifier.h"
#include "InstancedStanceModifier.generated.h"

#define UE_API MOVER_API

class UCharacterMoverComponent;
class UMoverComponent;

/** Per-activation state for UStanceModifierLogic. */
USTRUCT(BlueprintType)
struct FStanceModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FStanceModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/** The stance this activation puts the actor in. Prone isn't implemented: an activation in prone ends itself. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	EStanceMode ActiveStance = EStanceMode::Crouch;
};

template<>
struct TStructOpsTypeTraits<FStanceModifierData> : public TStructOpsTypeTraitsBase2<FStanceModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Stances, as an instanced movement modifier: puts the actor into a stance like crouch or prone (not implemented),
 * affecting its max acceleration, max speed and capsule height. Instanced counterpart of FStanceModifier, with the same
 * behavior; the stance lives in FStanceModifierData.
 *
 * Like FStanceModifier, this uses the actor's CDO to restore "standing" values, assumes the updated component is a
 * capsule, and reaches the actor through the UMoverComponent that owns the simulation. Without one it does nothing.
 */
UCLASS(MinimalAPI)
class UStanceModifierLogic : public UMovementModifierLogic
{
	GENERATED_BODY()

public:
	UE_API UStanceModifierLogic();

	UE_API virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override;

	UE_API virtual void OnActivated(const FInstancedMovementModifierActivatedParams& Params) override;
	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;
	UE_API virtual void OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params) override;

	/** Returns true if the actor has room to return to its standing size. */
	UE_API virtual bool CanExpand(const UCharacterMoverComponent* MoverComp) const;

	/** Returns true if expanding should keep the base of the capsule in place, rather than expanding about its center. */
	UE_API virtual bool ShouldExpandingMaintainBase(const UCharacterMoverComponent* MoverComp) const;

protected:
	/** Resizes the owner's capsule and eye height, and offsets the capsule and visual component to keep the actor grounded. */
	UE_API virtual void AdjustCapsule(UMoverComponent* MoverComp, float OldHalfHeight, float NewHalfHeight, float NewEyeHeight) const;

	/** Applies the movement settings of Stance, such as acceleration and max speed. */
	UE_API void ApplyMovementSettings(UMoverComponent* MoverComp, EStanceMode Stance) const;

	/** Restores the movement settings changed by ApplyMovementSettings to the owner's CDO values. */
	UE_API void RevertMovementSettings(UMoverComponent* MoverComp) const;
};

#undef UE_API
