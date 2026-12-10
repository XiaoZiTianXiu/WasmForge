// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "MoveLibrary/MovementUtilsTypes.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"
#include "MoverTestInstancedModifiers.generated.h"

/**
 * Records instanced modifier callback activity for test assertions. Owned by the logic object, which every activation of that
 * logic shares, so the counts stay observable however often the sync state clones the activations' data.
 */
struct FTestInstancedModifierCallLog
{
	int32 RegisteredCount = 0;
	int32 UnregisteredCount = 0;
	int32 ActivationCount = 0;
	int32 DeactivationCount = 0;
	int32 PreMovementCount = 0;
	int32 PostMovementCount = 0;
	int32 ContextSimulationCallCount = 0;
	TArray<int32> PreMovementServerFrames;

	/** Active instanced modifier counts seen by the last activation / deactivation, in the output and starting sync states. */
	int32 LastActivationOutputModifierCount = INDEX_NONE;
	int32 LastActivationStartingModifierCount = INDEX_NONE;
	int32 LastDeactivationOutputModifierCount = INDEX_NONE;

	/** The activation's StartSimTimeMs as seen from inside the last OnActivated. */
	double LastActivationStartSimTimeMs = -1.0;
};

/** Per-activation data for the test modifier. */
USTRUCT()
struct FTestSimpleModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FTestSimpleModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	virtual void NetSerialize(FArchive& Ar) override;

	/** Incremented from OnPreMovement, proving per-instance data is mutable and survives into the sync state. */
	UPROPERTY()
	int32 PreMovementTickCount = 0;

	/**
	 * Reported by UTestSimpleModifier::GetGameplayTags, so tags can differ between activations of the same logic. Not
	 * replicated or compared, so serialization tests don't depend on resolving gameplay tags by name.
	 */
	UPROPERTY()
	FGameplayTag GrantedTag;
};

/**
 * Data subtype used to verify that a derived instance data struct is accepted where its parent is expected.
 * Queue validation uses IsChildOf rather than exact type equality.
 */
USTRUCT()
struct FTestDerivedModifierData : public FTestSimpleModifierData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FTestDerivedModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
};

/** Test logic that records every simulation callback it receives. */
UCLASS()
class UTestSimpleModifier : public UMovementModifierLogic
{
	GENERATED_BODY()

public:
	UTestSimpleModifier();

	virtual void OnRegistered(const FInstancedMovementModifierRegistrationParams& Params) override;
	virtual void OnUnregistered(const FInstancedMovementModifierRegistrationParams& Params) override;
	virtual void OnActivated(const FInstancedMovementModifierActivatedParams& Params) override;
	virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;
	virtual void OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params) override;
	virtual void OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) override;

	/** Overrides only GetGameplayTags, so tag queries exercise the base HasGameplayTag that answers from it. */
	virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override;

	TSharedPtr<FTestInstancedModifierCallLog> CallLog;
};

/** Test logic that declares its callbacks safe to run off the game thread. */
UCLASS()
class UTestAsyncModifier : public UTestSimpleModifier
{
	GENERATED_BODY()

public:
	virtual bool SupportsAsync() const override { return true; }
};

/** Per-activation data for UTestSpeedModifier. */
USTRUCT()
struct FTestSpeedModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FTestSpeedModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	virtual void NetSerialize(FArchive& Ar) override;

	/** Added to UMoveForwardMode's speed while this activation is active, in cm/s. */
	UPROPERTY()
	float MaxSpeedBonus = 0.0f;
};

/**
 * Test logic that adds to the test object's max speed. It has no callbacks: UMoveForwardMode reads the bonus from the active
 * activations in its starting sync state, so the effect is a pure function of state and rolls back with it.
 */
UCLASS()
class UTestSpeedModifier : public UMovementModifierLogic
{
	GENERATED_BODY()

public:
	UTestSpeedModifier();

	/** Returns the sum of MaxSpeedBonus over the active activations in Modifiers that use this logic. */
	static float SumMaxSpeedBonus(const FMovementModifierInstanceGroup& Modifiers);
};

/** Per-activation data for UTestVelocityModifier. */
USTRUCT(BlueprintType)
struct FTestVelocityModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FTestVelocityModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	virtual void NetSerialize(FArchive& Ar) override;

	/** World-space velocity proposed every substep. */
	UPROPERTY(BlueprintReadWrite, Category = Test)
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = Test)
	EMoveMixMode MixMode = EMoveMixMode::AdditiveVelocity;

	UPROPERTY(BlueprintReadWrite, Category = Test)
	uint8 Priority = 0;

	/** Incremented by the native OnActivated, showing whether it ran for this activation. */
	UPROPERTY(BlueprintReadWrite, Category = Test)
	int32 NativeActivationCount = 0;
};

/**
 * Test logic that proposes its activation's velocity with its mix mode and priority. Blueprintable and async-capable like a typical
 * native modifier, so it can also stand in for the native parent of a Blueprint subclass.
 */
UCLASS(Blueprintable)
class UTestVelocityModifier : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UTestVelocityModifier();

	virtual bool SupportsAsync() const override { return true; }

	virtual void OnActivated(const FInstancedMovementModifierActivatedParams& Params) override;
	virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	virtual uint8 GetMovePriority() const override;

	/** The reasons the native OnActivated received, in order. */
	TArray<EMovementModifierActivationReason> NativeActivationReasons;

	/** The reasons the native OnDeactivated received, in order. */
	TArray<EMovementModifierDeactivationReason> NativeDeactivationReasons;
};

/** Data derived from FTestVelocityModifierData, for checking that a base logic class reaches its own fields in a derived data type. */
USTRUCT()
struct FTestScaledVelocityModifierData : public FTestVelocityModifierData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FTestScaledVelocityModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	UPROPERTY()
	double Scale = 1.0;
};

/** Proposes UTestVelocityModifier's move, read by the base class from the derived data, scaled by the derived data's Scale. */
UCLASS()
class UTestScaledVelocityModifier : public UTestVelocityModifier
{
	GENERATED_BODY()

public:
	UTestScaledVelocityModifier();

	virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
};

/** Test data with a broken Clone() that returns null, for checking that requests carrying it are rejected rather than crashing. */
USTRUCT()
struct FTestNullCloneModifierData : public FTestSimpleModifierData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return nullptr; }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
};

/**
 * Test logic that proposes an empty additive move naming PreferredModeName on every substep, and records the movement mode each
 * proposal was generated in.
 */
UCLASS()
class UTestPreferredModeModifier : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override
	{
		GenerateMoveModeNames.Add(Params.StartingState.SyncState.MovementMode);
		OutProposedMove.PreferredMode = PreferredModeName;
		return true;
	}

	FName PreferredModeName;

	/** The starting state's movement mode at each GenerateMove call, in order. */
	mutable TArray<FName> GenerateMoveModeNames;
};

/** Test logic that proposes an OverrideAll move with a fixed velocity, carrying the Mover.AnimRootMotion tag if bIsAnimRootMotion. */
UCLASS()
class UTestOverrideAllModifier : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override
	{
		OutProposedMove.MixMode = EMoveMixMode::OverrideAll;
		OutProposedMove.LinearVelocity = Velocity;
		return true;
	}

	virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override
	{
		if (bIsAnimRootMotion)
		{
			InOutTags.AddTag(Mover_AnimRootMotion);
		}
	}

	FVector Velocity = FVector::ZeroVector;
	bool bIsAnimRootMotion = false;
};

/**
 * Stands in for a backend that routes effects queued from inside the tick away from the game thread staging queue (as ChaosMover
 * does), recording them instead.
 */
UCLASS()
class UTestInTickEffectRecordingSimulation : public UMoverSimulation
{
	GENERATED_BODY()

public:
	virtual void QueueInstantMovementEffect_Internal(const FMoverTimeStep& TimeStep, TSharedPtr<FInstantMovementEffect> Effect) override
	{
		InTickEffects.Add(MoveTemp(Effect));
	}

	TArray<TSharedPtr<FInstantMovementEffect>> InTickEffects;
};

/** Data for UTestStartingVelocityModifier. */
USTRUCT()
struct FTestStartingVelocityModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FTestStartingVelocityModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual bool operator==(const FMovementModifierInstancedData& Other) const override;

	/** Whether the activation proposes the starting state's velocity as an override, every substep. */
	UPROPERTY()
	bool bProposeStartingVelocity = false;

	/** Whether its deactivation queues a finish velocity effect that sets FinishVelocity. */
	UPROPERTY()
	bool bSetVelocityOnDeactivation = false;

	/** Whether its post-movement callback queues the same effect, every substep. */
	UPROPERTY()
	bool bSetVelocityOnPostMovement = false;

	UPROPERTY()
	FVector FinishVelocity = FVector::ZeroVector;
};

/**
 * Test logic for the order of a substep's instant effects and move generation: an activation can propose the starting velocity, and
 * one can set the velocity through an instant effect queued from its deactivation, as a finish velocity does, or from post-movement.
 */
UCLASS()
class UTestStartingVelocityModifier : public UMovementModifierLogic, public IMoveProposer
{
	GENERATED_BODY()

public:
	UTestStartingVelocityModifier();

	virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;
	virtual void OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) override;
	virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;

private:
	void QueueFinishVelocityEffect(const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep) const;
};
