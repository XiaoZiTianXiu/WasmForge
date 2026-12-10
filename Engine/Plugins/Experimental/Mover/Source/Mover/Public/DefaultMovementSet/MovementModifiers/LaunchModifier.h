// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "LaunchModifier.generated.h"

#define UE_API MOVER_API

/** Per-activation state for ULaunchModifierLogic. */
USTRUCT(BlueprintType)
struct FLaunchModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FLaunchModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FLaunchModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** Velocity to apply to the actor, combined with the other moves by MixMode. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover, meta = (ForceUnits = "cm/s"))
	FVector LaunchVelocity = FVector::ZeroVector;

	/** Optional movement mode to switch to before the launch velocity applies. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FName ForceMovementMode = NAME_None;
};

template<>
struct TStructOpsTypeTraits<FLaunchModifierData> : public TStructOpsTypeTraitsBase2<FLaunchModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Launch, as an instanced movement modifier: applies a velocity to the actor, after optionally switching it to a movement mode (as the
 * move's preferred mode, honored on the activation's first substep). Lasts one substep by default. Counterpart of FLayeredMove_Launch
 * and ULaunchMoveLogic.
 */
UCLASS(MinimalAPI, Blueprintable)
class ULaunchModifierLogic : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UE_API ULaunchModifierLogic();

	virtual bool SupportsAsync() const override { return true; }

	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;
};

#undef UE_API
