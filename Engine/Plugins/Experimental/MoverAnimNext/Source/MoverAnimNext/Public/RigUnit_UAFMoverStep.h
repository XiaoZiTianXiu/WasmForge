// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/TrajectoryTypes.h"
#include "AnimNextExecuteContext.h"
#include "GameplayTagContainer.h"
#include "Graph/RigUnit_AnimNextBase.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAFMoverTypes.h"

#include "RigUnit_UAFMoverStep.generated.h"

#define UE_API MOVERANIMNEXT_API

/*
 * Graph units that read and write Mover step data from inside the step event, one per topic. Each unit reads from
 * the Context pin of type FUAFMoverStepContext and finds its data in the step start state or its blackboard.
 * All outputs return defaults and Is Valid is false when called outside an active Mover step.
 */

/** The step itself: its length, server frame and whether it is a replay after a network correction. */
USTRUCT(meta=(DisplayName="Get Mover Step Info", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Frame,Delta,Resim,Simulation,Rollback"))
struct FRigUnit_UAFMoverGetStepInfo : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// Length of the step the graph is advancing by, in seconds
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	float StepSeconds = 0.0f;

	// Server frame number of this step; the same frame is replayed with the same number during a resimulation
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	int32 ServerFrame = INDEX_NONE;

	// True when the step is a resimulation. The graph was restored from the snapshot it produced on the original run.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsResimulating = false;

	// True when this event is running inside a Mover step
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/** The transform state at the start of the step, in world space: where the character is before the step moves it. */
USTRUCT(meta=(DisplayName="Get Mover Transform State", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Location,Orientation,Velocity,Angular,Simulation"))
struct FRigUnit_UAFMoverGetTransformState : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// World-space location at the start of the step
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FVector Location = FVector::ZeroVector;

	// World-space orientation at the start of the step
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FRotator Orientation = FRotator::ZeroRotator;

	// World-space linear velocity at the start of the step, in centimeters per second
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FVector Velocity = FVector::ZeroVector;

	// Degrees per second, about world axes
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FVector AngularVelocityDegrees = FVector::ZeroVector;

	// True when this event is running inside a Mover step whose state carries a transform
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/** The movement mode the step runs in. */
USTRUCT(meta=(DisplayName="Get Mover Movement Mode", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Mode,Walking,Falling,Simulation"))
struct FRigUnit_UAFMoverGetMovementMode : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// Name of the movement mode the step runs in, as registered on the mover component (Walking, Falling, ...)
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FName MovementMode;

	// True when this event is running inside a Mover step
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/** The gameplay tags from the step start state: mode, modifier and layered move tags. */
USTRUCT(meta=(DisplayName="Get Mover Gameplay Tags", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Tags,Gameplay,Simulation"))
struct FRigUnit_UAFMoverGetGameplayTags : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// Tags from the step start state: the movement mode's, plus any active modifier and layered move tags.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FGameplayTagContainer Tags;

	// True when this event is running inside a Mover step
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/** The floor the movement mode found when it queried for one during this step. */
USTRUCT(meta=(DisplayName="Get Mover Floor Result", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Floor,Ground,Hit,Simulation"))
struct FRigUnit_UAFMoverGetFloorResult : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// The floor query result from the step blackboard: hit, distance, walkability.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FFloorCheckResult FloorResult;

	// True when this event is running inside a Mover step whose blackboard holds a floor result
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/**
 * The trajectory the simulation host predicts from this step's start state, as world-space samples. Available to
 * motion matching and any node that takes a trajectory. Predicted once per run on the first unit that asks.
 */
USTRUCT(meta=(DisplayName="Get Mover Step Trajectory", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Trajectory,Prediction,Simulation,Rollback"))
struct FRigUnit_UAFMoverGetStepTrajectory : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// World-space samples. Time 0 is at the step start state; positive times are future samples. Empty when the simulation cannot predict.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FTransformTrajectory Trajectory;

	// True when this event is running inside a Mover step that predicted a trajectory
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/**
 * Motion matching trajectory: past history (t < 0), current transform (t = 0), and predicted future (t > 0),
 * all in visual component world space. Built on the first call per run; subsequent calls return the same result
 * regardless of their parameters.
 */
USTRUCT(meta=(DisplayName="Get Mover Motion Matching Trajectory", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Trajectory,Motion,Matching,History,Prediction,Simulation"))
struct FRigUnit_UAFMoverGetMotionMatchingTrajectory : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// Past samples before time 0
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input, ClampMin = "0"))
	int32 NumHistorySamples = 10;

	// Seconds between two past samples
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input, ClampMin = "0.001"))
	float HistoryStepSeconds = 0.05f;

	// Future samples after time 0
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input, ClampMin = "0"))
	int32 NumFutureSamples = 15;

	// Seconds between two future samples
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input, ClampMin = "0.001"))
	float FutureStepSeconds = 0.1f;

	// Visual component world-space samples, oldest first. Time 0 is at the step start state. Empty outside a Mover step or when the simulation cannot predict.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FTransformTrajectory Trajectory;

	// True when this event is running inside a Mover step that produced a trajectory
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/**
 * Sends the pose this step produced to the Mover step, which carries it to the game thread with the simulation output.
 * Wire it to the result of Run Anim Node With Mover Snapshot. Does nothing outside an active Mover step.
 */
USTRUCT(meta=(DisplayName="Set Mover Step Pose", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Pose,Output,Simulation,Rollback"))
struct FRigUnit_UAFMoverSetStepPose : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// The pose this step produced, as output by Run Anim Node
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFValueBundle Pose;

	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

/**
 * Sends the root motion attribute from the pose to the Mover step. The mixer converts it to a velocity and blends it
 * over the step move (see Set Mover Move Blend). Does nothing outside a Mover step or when the pose carries no
 * root motion attribute.
 */
USTRUCT(meta=(DisplayName="Set Mover Step Root Motion", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Root,Motion,Delta,Velocity,Simulation"))
struct FRigUnit_UAFMoverSetStepRootMotion : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// The pose this step produced, as output by Run Anim Node
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFValueBundle Pose;

	// True when the pose carried a root motion attribute and it was handed to the step
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bRootMotionFound = false;

	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

/**
 * Sends a root motion delta computed by the graph to the Mover step, bypassing the pose root motion attribute.
 * Has the same effect as Set Mover Step Root Motion. Does nothing outside a Mover step.
 */
USTRUCT(meta=(DisplayName="Set Mover Step Root Motion Delta", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Root,Motion,Delta,Velocity,Simulation"))
struct FRigUnit_UAFMoverSetStepRootMotionDelta : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// Root motion delta for this step, in mesh component space.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FTransform RootMotionDelta = FTransform::Identity;

	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

/**
 * Controls how much of the step move the root motion replaces. A weight of 1 overrides the move; 0 leaves it.
 * Keep Base Vertical Velocity lets the movement mode control vertical velocity. Does nothing outside a Mover step.
 */
USTRUCT(meta=(DisplayName="Set Mover Move Blend", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Blend,Weight,Root,Motion,Simulation"))
struct FRigUnit_UAFMoverSetMoveBlend : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// 0 leaves the step's move, 1 replaces it with the root motion
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input, ClampMin = "0", ClampMax = "1"))
	float Weight = 1.0f;

	// Lets the movement mode control the move's vertical velocity.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	bool bKeepBaseVerticalVelocity = false;

	// When off, only root motion translation drives the move; the movement mode keeps its own turning.
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	bool bApplyRootMotionRotation = true;

	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

/** The move the Mover step would execute without the graph: the mode's move merged with the layered moves. */
USTRUCT(meta=(DisplayName="Get Mover Base Move", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Move,Velocity,Base,Simulation"))
struct FRigUnit_UAFMoverGetBaseMove : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// World-space linear velocity of the base move, in centimeters per second
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FVector LinearVelocity = FVector::ZeroVector;

	// Degrees per second, about world axes
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	FVector AngularVelocityDegrees = FVector::ZeroVector;

	// True inside a Mover step that handed the graph a base move
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Output))
	bool bIsValid = false;
};

/** Sets the move the Mover step executes, in place of the mixer's own blend. Does nothing outside a Mover step. */
USTRUCT(meta=(DisplayName="Set Mover Final Move", Category="Mover", NodeColor="0, 1, 1", Keywords="Mover,Step,Move,Velocity,Final,Override,Simulation"))
struct FRigUnit_UAFMoverSetFinalMove : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute() override;

	// The Context parameter of the event this unit runs in
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FUAFMoverStepContext Context;

	// World-space linear velocity, in centimeters per second
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FVector LinearVelocity = FVector::ZeroVector;

	// Degrees per second, about world axes
	UPROPERTY(EditAnywhere, Category = "Mover", meta = (Input))
	FVector AngularVelocityDegrees = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

#undef UE_API
