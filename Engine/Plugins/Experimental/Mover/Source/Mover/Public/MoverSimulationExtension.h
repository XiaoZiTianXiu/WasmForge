// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MoverSimulationTypes.h"


// Context for IMoverSimulationExtension::OnPreStep. Allows writes to simulation state.
struct FMoverPreStepContext
{
	const FMoverTimeStep& TimeStep;
	// The input the step will use, after any network override. Writable so an extension can normalize or complete it.
	FMoverInputCmdContext& InputCmd;
	// The step's start state. It is rolled back and replicated, and the server may correct what you write here.
	FMoverSyncState& SyncState;
	// Rolled back, not replicated. Persists across steps.
	FMoverAuxStateContext& AuxState;
	// This step's output for the game thread. It is empty at this point.
	// The step writes to it after OnPreStep, and may add to or replace what you write here. OnPostStep sees the final
	// result. See FMoverPostStepContext.
	FMoverDataCollection& AdditionalOutputData;
	// The simulation's extension data, found by type. See IMoverSimulationExtension.
	const FMoverDataCollection& ExtensionData;
	// The simulation, the simulation thread view of its rollback blackboard, and the owner, as the movement modes
	// receive them.
	// The regular blackboard is Simulation->GetBlackboard(). Its floor and water results (for example
	// CommonBlackboard::LastFloorResult) depend on the hook:
	// - In OnPreStep, they come from the previous step, because this step's floor check has not run yet.
	// - In OnPostStep, they come from this step.
	const FMoverSimContext& SimContext;
};

// Context for IMoverSimulationExtension::OnPostStep.
// SyncState and AuxState hold the step's final state. Both are writable, so an extension can store what it needs for
// the next step (for example, a UAF graph snapshot):
// - Use AuxState for data that stays local.
// - Use SyncState for data that must replicate.
// The movement of this step is already done, so neither write affects it.
// Per-frame results for the game thread go in AdditionalOutputData (for example, a UAF pose).
// Only the NetworkPrediction and Standalone backends keep aux state between steps. ChaosMover does not support aux
// state and discards it after every step. On ChaosMover, keep local data in the simulation's local sim state, and
// replicated data in the sync state.
struct FMoverPostStepContext
{
	const FMoverTimeStep& TimeStep;
	FMoverSyncState& SyncState;
	FMoverAuxStateContext& AuxState;
	// Sent to the game thread with the frame. There, UMoverComponent::OnAdditionalSimulationOutput and
	// GetAdditionalSimulationOutput give access to it.
	// Backends that interpolate their output between frames (ChaosMover) interpolate this data too. So every struct you
	// write here needs an Interpolate implementation.
	FMoverDataCollection& AdditionalOutputData;
	// The simulation's extension data, found by type. See IMoverSimulationExtension.
	const FMoverDataCollection& ExtensionData;
	// See FMoverPreStepContext::SimContext.
	const FMoverSimContext& SimContext;
};

/**
 * Code that runs inside each Mover simulation step, on whatever thread the backend steps on. On ChaosMover in async
 * mode, that is a physics worker thread.
 *
 * Registration:
 * - Register with UMoverComponent::AddSimulationExtension, under a name, and optionally ordered relative to another
 *   extension.
 * - From Blueprint, implement the MoverBlueprintSimulationExtension interface instead.
 * - Changes to the extension set or to the extension data take effect at the start of the next step.
 * - The component drops all extensions and extension data at EndPlay. So register from code that runs on every
 *   BeginPlay.
 * - The last reference to a removed extension may be released on the simulation thread.
 *
 * State:
 * - An extension is code, not state. Its hooks are const, and the extension object keeps nothing between calls.
 * - Per-simulation settings go in the extension data (UMoverComponent::SetSimulationExtensionData): one struct per
 *   extension type, found by type in every context. The garbage collector does not see these copies, so they must hold
 *   object references as TWeakObjectPtr only.
 * - Per-step state goes in SyncState, AuxState, or the rollback blackboard (SimContext.Blackboard). These roll back
 *   with the frame.
 *
 * Threading and determinism:
 * - The hooks run again for every step of a resimulation, in parallel across characters, and at the same time as game
 *   thread garbage collection. Share nothing mutable between instances, pin any object you access, and hold an
 *   FGCScopeGuard while you write object references or run script.
 * - Every write must be a deterministic function of the step's data, and must be identical on the server and on every
 *   client. Otherwise, the frame diverges every time it is compared.
 * - A struct added to the sync state needs NetSerialize, ShouldReconcile and Interpolate. On the Standalone backend,
 *   its type must also be listed in UMoverComponent::PersistentSyncStateDataTypes, or it is lost after the step.
 *
 * When the hooks run:
 * - Within each hook, extensions run in registration order.
 * - Neither hook runs on a step that the simulation does not run: an inactive simulation that only passes its state
 *   through, a character outside the resimulation bubble, or a step with no input.
 */
class IMoverSimulationExtension : public TSharedFromThis<IMoverSimulationExtension>
{
public:
	virtual ~IMoverSimulationExtension() = default;

	// Called once the step's input is final, before the movement mode state machine runs.
	virtual void OnPreStep(FMoverPreStepContext& Context) const {}

	// Called after the movement mode state machine has produced the step's state, before that state is sent out as
	// output.
	virtual void OnPostStep(FMoverPostStepContext& Context) const {}
};

// One registered extension on a mover component: the name it was registered under and the extension itself.
struct FMoverSimulationExtensionEntry
{
	FName Name;
	TSharedRef<IMoverSimulationExtension> Extension;
};
