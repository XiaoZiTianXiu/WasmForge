// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DefaultMovementSet/LayeredMoves/MontageStateProvider.h"
#include "DefaultMovementSet/MovementModifiers/MontageStateProviderInterface.h"
#include "DefaultMovementSet/MovementModifiers/MoveProposerSettings.h"
#include "MovementModifierLogic.h"
#include "MoveProposer.h"
#include "RootMotionModifier.h"
#include "AnimRootMotionModifier.generated.h"

#define UE_API MOVER_API

/** Per-activation state for UAnimRootMotionModifierLogic. */
USTRUCT(BlueprintType)
struct FAnimRootMotionModifierData : public FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FAnimRootMotionModifierData();

	virtual FMovementModifierInstancedData* Clone() const override { return new FAnimRootMotionModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;
	UE_API virtual void AddReferencedObjects(FReferenceCollector& Collector) const override;

	/** How the move mixes, its priority and the velocity left behind when the activation ends. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoveProposerSettings MoveSettings;

	/** The montage whose root motion is applied, and where its playback started. Also what simulated proxies replay. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FMoverAnimMontageState MontageState;
};

template<>
struct TStructOpsTypeTraits<FAnimRootMotionModifierData> : public TStructOpsTypeTraitsBase2<FAnimRootMotionModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/** How far the simulation has taken a sim-driven montage: when its blend-out was triggered and when it finished. Both are sticky once set. */
USTRUCT(BlueprintType)
struct FAnimRootMotionSimDrivenProgress
{
	GENERATED_BODY()

	/** Set the first time blend-out is triggered. The game thread calls Montage_Stop once when it sees it. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = Mover)
	bool bShouldBlendOut = false;

	/** Set when the montage reaches its end, or the duration runs out. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = Mover)
	bool bIsFinished = false;

	/** Server frame of the substep that triggered blend-out. INDEX_NONE if not triggered yet. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = Mover)
	int32 BlendOutServerFrame = INDEX_NONE;

	/** Server frame of the substep that finished the montage. INDEX_NONE if not finished yet. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = Mover)
	int32 FinishServerFrame = INDEX_NONE;

	UE_API bool operator==(const FAnimRootMotionSimDrivenProgress& Other) const;
	bool operator!=(const FAnimRootMotionSimDrivenProgress& Other) const { return !(*this == Other); }

	/**
	 * Corrections must restore the progress before a resimulation. Otherwise a client that finished or started blending out earlier than
	 * the server (e.g. from a warp target discrepancy) resimulates without root motion and can fall into another mode.
	 */
	UE_API void NetSerialize(FArchive& Ar);
};

/** Per-activation state for UAnimRootMotionSimDrivenModifierLogic. */
USTRUCT(BlueprintType)
struct FAnimRootMotionSimDrivenModifierData : public FAnimRootMotionModifierData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FAnimRootMotionSimDrivenModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const override;
	UE_API virtual void NetSerialize(FArchive& Ar) override;

	/**
	 * Simulation time when the activation started, set when it activates. FrameCount is only valid in fixed time steps; elapsed time is
	 * then computed from frames, which is exact.
	 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = Mover)
	FMoverTime StartMoverTime;

	/** The simulation's progress through the montage. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = Mover)
	FAnimRootMotionSimDrivenProgress Progress;
};

template<>
struct TStructOpsTypeTraits<FAnimRootMotionSimDrivenModifierData> : public TStructOpsTypeTraitsBase2<FAnimRootMotionSimDrivenModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Anim Root Motion, as an instanced movement modifier: applies root motion from a montage played on the primary visual component
 * (skeletal mesh), extracted from the montage independently of its playback. Counterpart of the FLayeredMove_AnimRootMotion layered
 * move. The activation ends itself if the montage stops playing on the mesh.
 *
 * Game thread only: it samples the mesh through the Mover component. Activations carry the Mover.AnimRootMotion.Montage tag.
 */
UCLASS(MinimalAPI)
class UAnimRootMotionModifierLogic : public UMovementModifierLogic, public IMoveProposer, public IMontageStateProvider
{
	GENERATED_BODY()

public:
	UE_API UAnimRootMotionModifierLogic();

	UE_API virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override;
	UE_API virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
	UE_API virtual uint8 GetMovePriority() const override;

	UE_API virtual bool GetMontageState(const FMovementModifierInstancedData& InstanceData, FMoverAnimMontageState& OutMontageState) const override;
};

/**
 * Async-capable Anim Root Motion: computes the root motion from the montage's data in the simulation, without touching the mesh, so it can
 * run off the game thread (e.g. in ChaosMover's async physics). Counterpart of the FLayeredMove_AnimRootMotion_SimDriven layered move.
 * Motion warping uses targets snapshotted to the simulation's blackboard. The simulation decides when the montage blends out and finishes,
 * and reports it through AppendMontageOutputEntry so the game thread follows; the activation ends once the montage finishes.
 */
UCLASS(MinimalAPI)
class UAnimRootMotionSimDrivenModifierLogic : public UAnimRootMotionModifierLogic
{
	GENERATED_BODY()

public:
	UE_API UAnimRootMotionSimDrivenModifierLogic();

	virtual bool SupportsAsync() const override { return true; }
	UE_API virtual void OnActivated(const FInstancedMovementModifierActivatedParams& Params) override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;

	UE_API virtual void AppendMontageOutputEntry(const FMovementModifierInstancedData& InstanceData, const FMoverTimeStep& TimeStep, TArray<FMoverSimDrivenMontageEntry>& OutEntries) const override;
};

/** Per-activation state for UAnimRootMotionConsumerModifierLogic. */
USTRUCT(BlueprintType)
struct FAnimRootMotionConsumerModifierData : public FAnimRootMotionModifierData
{
	GENERATED_BODY()

	virtual FMovementModifierInstancedData* Clone() const override { return new FAnimRootMotionConsumerModifierData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	// The mesh's root motion can only be consumed once, so the last consumption is kept for a resimulation, or a re-run of the same substep,
	// to reuse. Neither compared nor replicated.
	bool bHasConsumedRootMotion = false;
	FTransform ConsumedLocalRootMotion = FTransform::Identity;
	FMotionWarpingUpdateContext ConsumedWarpingContext;
	double ConsumedAtSimTimeMs = -UE_BIG_NUMBER;
};

template<>
struct TStructOpsTypeTraits<FAnimRootMotionConsumerModifierData> : public TStructOpsTypeTraitsBase2<FAnimRootMotionConsumerModifierData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Anim Root Motion that consumes the root motion the animation system already extracted on the primary visual component (skeletal mesh),
 * instead of sampling the montage. Counterpart of the FLayeredMove_AnimRootMotionConsumer layered move. The activation ends itself if the
 * montage stops playing on the mesh.
 *
 * Don't call PushDisableRootMotion on the montage instance when queueing this: the anim instance must keep extracting root motion for there
 * to be something to consume. Only suitable when animation and movement tick at the same rate.
 *
 * Game thread only. Activations carry the Mover.AnimRootMotion.Montage.Consumer tag.
 */
UCLASS(MinimalAPI)
class UAnimRootMotionConsumerModifierLogic : public UAnimRootMotionModifierLogic
{
	GENERATED_BODY()

public:
	UE_API UAnimRootMotionConsumerModifierLogic();

	UE_API virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const override;

	UE_API virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const override;
};

#undef UE_API
