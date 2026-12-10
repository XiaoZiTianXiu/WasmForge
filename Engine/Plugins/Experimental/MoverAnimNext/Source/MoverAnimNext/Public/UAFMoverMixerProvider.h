// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "MoveLibrary/MovementMixerProvider.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

#include "UAFMoverMixerProvider.generated.h"

class UUAFComponent;
struct FMoverDataCollection;
struct FMoverTimeStep;
struct FTickFunction;

// One UAF graph the mixer runs: which UUAFComponent on the actor hosts it and the id its snapshot is kept under
USTRUCT()
struct FUAFMoverGraphSelection
{
	GENERATED_BODY()

	// Component name on the actor; None takes the first UUAFComponent found
	UPROPERTY(EditAnywhere, Category = "Mover")
	FName UAFComponentName;

	// None uses the name of the UAF component.
	UPROPERTY(EditAnywhere, Category = "Mover")
	FName GraphId;
};

/**
 * Set as the Mover component's Movement Mixer Provider to run UAF graphs inside the Mover step. Each graph
 * implements the event named FinalizeMoveMixEventName, with its Context parameter of type FUAFMoverStepContext,
 * wired into Run Anim Node With Mover Snapshot, Set Mover Step Root Motion and Set Mover Step Pose.
 */
UCLASS(MinimalAPI, DisplayName = "UAF Mover Mixer")
class UUAFMoverMixerProvider : public UMovementMixerProvider
{
	GENERATED_BODY()

public:
	// The graphs to run inside the step. Empty runs the actor's first UAF component under its own name.
	UPROPERTY(EditAnywhere, Category = "Mover")
	TArray<FUAFMoverGraphSelection> Graphs;

	// User Defined Event the mixer runs in each graph at the final move mix, once per step
	UPROPERTY(EditAnywhere, Category = "Mover")
	FName FinalizeMoveMixEventName = TEXT("Mover_OnFinalizeMoveMix");

	// Name of the event parameter of type FUAFMoverStepContext. Must match the name declared on the event's Event Parameters trait.
	UPROPERTY(EditAnywhere, Category = "Mover")
	FName ContextParameterName = TEXT("MoverStepContext");

	// UAF module event to order after Mover's ApplyState tick, so it reads this frame's interpolated step pose.
	// None leaves the module's tick ordering unchanged.
	UPROPERTY(EditAnywhere, Category = "Mover")
	FName EventOrderedAfterApplyState;

	// Samples in the trajectory Get Mover Step Trajectory predicts, each TrajectorySecondsPerStep apart
	UPROPERTY(EditAnywhere, Category = "Mover|Trajectory", meta = (ClampMin = "1"))
	int32 TrajectorySteps = 15;

	// Seconds between two predicted samples
	UPROPERTY(EditAnywhere, Category = "Mover|Trajectory", meta = (ClampMin = "0.001"))
	float TrajectorySecondsPerStep = 0.1f;

	MOVERANIMNEXT_API virtual TSharedPtr<FMovementMixer> CreateMixer(UMoverComponent& Mover) override;
	MOVERANIMNEXT_API virtual void OnMixerRemoved(UMoverComponent& Mover) override;

private:
	struct FBoundGraph
	{
		FName GraphId;
		TWeakObjectPtr<UUAFComponent> Component;
		// The Mover tick ordering that was added for this graph, removed when the graph is unbound.
		TWeakObjectPtr<UObject> OrderedTickOwner;
		FTickFunction* OrderedTickFunction = nullptr;
	};
	TArray<FBoundGraph> BoundGraphs;
	FDelegateHandle OutputHandle;

	void HandleAdditionalSimulationOutput(const FMoverTimeStep& TimeStep, const FMoverDataCollection& AdditionalOutputData);
};
