// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/TrajectoryTypes.h"
#include "Component/AnimNextComponent.h"
#include "LODPose.h"
#include "MoveLibrary/MovementUtilsTypes.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAFMoverSimulationHost.h"

#include "UAFMoverTypes.generated.h"

#define UE_API MOVERANIMNEXT_API

// Identifies one UAF graph running inside a simulation step. Rollbacks match snapshot entries to bindings by graph id.
USTRUCT()
struct FUAFMoverGraphBinding
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FName GraphId;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	TWeakObjectPtr<UUAFComponent> Component;

	// Event the step runs in the graph, and the name of the parameter it passes the step context into.
	// The event's Event Parameters trait matches arguments by name.
	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FName EventName;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FName ContextParameterName;
};

// The graphs this simulation's step runs. Stored in the Mover component's extension data via
// UMoverComponent::SetSimulationExtensionData. One struct per simulation, one entry per graph.
USTRUCT()
struct FUAFMoverExtensionData : public FMoverDataStructBase
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	TArray<FUAFMoverGraphBinding> Graphs;

	UE_API FUAFMoverGraphBinding* FindGraph(FName GraphId);

	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual FMoverDataStructBase* Clone() const override { return new FUAFMoverExtensionData(*this); }
};

// One graph's captured state, keyed by its binding's id.
USTRUCT()
struct FUAFMoverGraphSnapshotEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FName GraphId;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FUAFAnimNodeStateSnapshot Snapshot;

	// Server frame the snapshot was captured at; INDEX_NONE until the first capture
	UPROPERTY(VisibleAnywhere, Category = "UAF")
	int32 CapturedFrame = INDEX_NONE;
};

// Captured state of every UAF graph this simulation runs, one entry per binding.
// The graph step reads each entry before its graph runs and writes the capture back after.
// Lives in the simulation host's step state and rolls back with the frame.
USTRUCT()
struct FUAFMoverGraphSnapshot : public FMoverDataStructBase
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	TArray<FUAFMoverGraphSnapshotEntry> Entries;

	// The entry for this graph, added empty when missing (the graph's first step)
	UE_API FUAFMoverGraphSnapshotEntry& FindOrAddEntry(FName GraphId);
	UE_API const FUAFMoverGraphSnapshotEntry* FindEntry(FName GraphId) const;

	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual FMoverDataStructBase* Clone() const override { return new FUAFMoverGraphSnapshot(*this); }
	UE_API virtual bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess) override;
	UE_API virtual bool ShouldReconcile(const FMoverDataStructBase& AuthorityState) const override;
	UE_API virtual void Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct) override;
	UE_API virtual void ToString(FAnsiStringBuilderBase& Out) const override;
};

// Pose the graph produced for one step. Carried in the simulation's additional output data to the game thread,
// where it is interpolated between steps.
USTRUCT()
struct FUAFMoverPose : public FMoverDataStructBase
{
	GENERATED_BODY()

	// Local-space bone transforms at the LOD the graph evaluated. The reference pose pointer inside belongs to the
	// graph and is valid while its skeletal mesh lives. FLODPoseHeap is not a UPROPERTY-compatible type.
	UE::UAF::FLODPoseHeap LODPose;

	// True until the graph has written a pose; interpolation then leaves this struct alone
	UPROPERTY(VisibleAnywhere, Category = "UAF")
	bool bIsRefPose = true;

	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual FMoverDataStructBase* Clone() const override { return new FUAFMoverPose(*this); }
	UE_API virtual void Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct) override;
	UE_API virtual void ToString(FAnsiStringBuilderBase& Out) const override;
};

// What one graph produced in one frame. The frame tells whether the graph already ran this step.
USTRUCT()
struct FUAFMoverGraphStepResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FName GraphId;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	int32 Frame = INDEX_NONE;

	// Set Mover Step Root Motion: the root motion delta of the step
	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FTransform RootMotionDelta = FTransform::Identity;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	bool bRootMotionWritten = false;

	// Set Mover Move Blend
	UPROPERTY(VisibleAnywhere, Category = "UAF")
	float BlendWeight = 1.0f;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	bool bKeepBaseVerticalVelocity = false;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	bool bApplyRootMotionRotation = true;

	// Set Mover Final Move: replaces the mixer's blend when written
	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FVector FinalLinearVelocity = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FVector FinalAngularVelocityDegrees = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	bool bFinalMoveWritten = false;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	bool bPoseWritten = false;
};

// The results of every graph this simulation ran, one per graph binding, in the simulation host's step state.
USTRUCT()
struct FUAFMoverGraphStepResults : public FMoverDataStructBase
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	TArray<FUAFMoverGraphStepResult> Results;

	UE_API FUAFMoverGraphStepResult* FindResult(FName GraphId);
	UE_API FUAFMoverGraphStepResult& FindOrAddResult(FName GraphId);

	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual FMoverDataStructBase* Clone() const override { return new FUAFMoverGraphStepResults(*this); }
	UE_API virtual bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess) override;
	UE_API virtual bool ShouldReconcile(const FMoverDataStructBase& AuthorityState) const override;
	UE_API virtual void Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct) override;
	UE_API virtual void ToString(FAnsiStringBuilderBase& Out) const override;
};

// Where the character was at the start of one past step, in actor space
USTRUCT()
struct FUAFMoverTrajectoryHistorySample
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FVector Position = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	FQuat Facing = FQuat::Identity;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	double SimTimeMs = 0.0;
};

// The character's recent path, oldest first, in the simulation host's step state. Each step appends its start
// transform, so resimulated steps and the server read the same history the original step did.
USTRUCT()
struct FUAFMoverTrajectoryHistory : public FMoverDataStructBase
{
	GENERATED_BODY()

	static constexpr double MaxSeconds = 2.0;

	UPROPERTY(VisibleAnywhere, Category = "UAF")
	TArray<FUAFMoverTrajectoryHistorySample> Samples;

	// Appends the step start transform and drops samples older than MaxSeconds.
	UE_API void Record(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep);

	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
	virtual FMoverDataStructBase* Clone() const override { return new FUAFMoverTrajectoryHistory(*this); }
	UE_API virtual bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess) override;
	UE_API virtual bool ShouldReconcile(const FMoverDataStructBase& AuthorityState) const override;
	UE_API virtual void Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct) override;
	UE_API virtual void ToString(FAnsiStringBuilderBase& Out) const override;
};

// Parameters for FUAFMoverStepContext::GetPredictedTrajectoryForMotionMatching.
struct FUAFMotionMatchingTrajectoryParams
{
	// Number of past samples, not including t=0.
	int32 NumHistorySamples = 10;

	// Seconds between history samples.
	float HistoryStepSeconds = 0.05f;

	// Number of future samples, not including t=0.
	int32 NumFutureSamples = 15;

	// Seconds between future samples.
	float FutureStepSeconds = 0.1f;
};

namespace UE::UAF::Mover
{
	// Serial of the step run in progress on this thread; 0 outside a run
	UE_API uint32 CurrentStepRunSerial();
}

// Trajectory cache for one step context run. Computed at most once per run and shared across all copies of the
// context on graph pins.
struct FUAFMoverStepTrajectoryCache
{
	TOptional<FTransformTrajectory> PredictedTrajectory;
	bool bPredictedTrajectoryResolved = false;

	TOptional<FTransformTrajectory> MotionMatchingPredictedTrajectory;
	bool bMotionMatchingPredictedTrajectoryResolved = false;
};

// Context for one run of the graph inside a Mover step. Passed to the event as its Context parameter.
// Its pointers are valid only during the run: a copy kept in a graph variable resolves to no step
// afterwards, because its run serial no longer matches the run in progress.
USTRUCT(BlueprintType)
struct FUAFMoverStepContext
{
	GENERATED_BODY()

	// The run this context belongs to (UE::UAF::Mover::CurrentStepRunSerial). Zero outside a run.
	uint32 RunSerial = 0;

	// The substep's start state. Null outside a step.
	const FMoverTickStartData* StartState = nullptr;

	// The step the graph runs in
	FMoverTimeStep TimeStep;

	// The simulation running the step. Null outside a step.
	const FMoverSimContext* SimContext = nullptr;

	// The simulation host for the simulation in SimContext. Null outside a step.
	TSharedPtr<IUAFMoverSimulationHost> Host;

	// The movement mode's move and the merged layered moves. Either can be null when that side contributed nothing.
	const FProposedMove* ModeMove = nullptr;
	const FProposedMove* StackMove = nullptr;

	// The graph's snapshot for this step, restored before the anim node runs and captured after. Null outside a step.
	FUAFAnimNodeStateSnapshot* Snapshot = nullptr;

	// Server frame of the snapshot being restored. INDEX_NONE for an empty snapshot.
	int32 SnapshotCapturedFrame = INDEX_NONE;

	// Where the Set Mover units write. Null outside a step.
	FUAFMoverGraphStepResult* OutResult = nullptr;
	FUAFMoverPose* OutPose = nullptr;

	// Trajectory prediction parameters, from the UAF mixer provider
	int32 PredictionSteps = 15;
	float PredictionSecondsPerStep = 0.1f;

	// The run's shared trajectories. Null outside a step.
	FUAFMoverStepTrajectoryCache* Scratch = nullptr;

	// Returns true when this context belongs to the step currently running on this thread.
	UE_API bool IsInStep() const;

	// Returns the trajectory predicted from this substep's start state: world-space samples, time 0 at the start state,
	// future at positive times. Predicted on the first call. Returns null when the simulation cannot predict.
	UE_API const FTransformTrajectory* GetPredictedTrajectory() const;

	// Returns the full motion matching trajectory: past history from FUAFMoverTrajectoryHistory (t < 0), current
	// position (t = 0), and resampled future (t > 0), all in visual component world space.
	UE_API const FTransformTrajectory* GetPredictedTrajectoryForMotionMatching(const FUAFMotionMatchingTrajectoryParams& Params) const;
};

namespace UE::UAF::Mover
{
	// Marks an active step run on this thread for its lifetime and assigns the context its run serial.
	struct FUAFMoverStepRunScope
	{
		UE_API explicit FUAFMoverStepRunScope(FUAFMoverStepContext& Context);
		UE_API ~FUAFMoverStepRunScope();
	};
}

#undef UE_API
