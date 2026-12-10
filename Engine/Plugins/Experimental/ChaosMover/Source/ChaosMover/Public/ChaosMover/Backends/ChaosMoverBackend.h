// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Backends/MoverBackendLiaison.h"
#include "Chaos/Character/CharacterGroundConstraint.h"
#include "Chaos/Declares.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/PathedMovement/ChaosPathedMovementTypes.h"
#include "Components/ActorComponent.h"

#include "ChaosMoverBackend.generated.h"

class UMoverComponent;
class UNetworkPhysicsComponent;
class FAsyncNetworkPhysicsComponent;
class INetworkPhysicsInputState_Internal;

namespace Chaos
{
	class FCharacterGroundConstraint;
	class FCharacterGroundConstraintProxy;

	class FJointConstraint;
	class FJointConstraintPhysicsProxy;
}

// The ChaosMoverBackend is the implementation of IMoverBackendLiaisonInterface in the ChaosMover case, i.e.
// when a character's movement uses Chaos networked physics
UCLASS(MinimalAPI)
class UChaosMoverBackend : public UObject, public IMoverBackendLiaisonInterface
{
	GENERATED_BODY()

public:
	CHAOSMOVER_API UChaosMoverBackend();

	// IMoverBackendLiaisonInterface
	CHAOSMOVER_API virtual bool IsAsync() const override;
	CHAOSMOVER_API virtual bool IsFixedDt() const override;
	CHAOSMOVER_API virtual bool ShouldResim() const override;
	CHAOSMOVER_API virtual float GetEventSchedulingMinDelaySeconds() const override;
	CHAOSMOVER_API virtual FMoverTime GetScheduledNetworkTime(const FMoverTime& Time) const override;
	CHAOSMOVER_API virtual double GetCurrentSimTimeMs() override;
	CHAOSMOVER_API virtual int32 GetCurrentSimFrame() override;
	// The tick functions this returns belong to the world's UChaosMoverSubsystem, not to this backend's object: one
	// ProduceInput anchor and one Finalize tick shared by every ChaosMover object in the world. A dependency added on
	// them orders against the input production or finalize of all of those objects, not just this one's.
	// SimulateMovement has no tick function in async mode.
	CHAOSMOVER_API virtual FMoverTickFunctionRef FindTickFunction(EMoverTickPhase MoverTickPhase) override;

	// --------------------------------------------------------------------------------------------
	// Lifecycle functions 
	// --------------------------------------------------------------------------------------------

	// The first ones are called in this order: Initialize, Start, Stop, Uninitialize.
	// On the actor path UChaosMoverBackendComponent calls them from InitializeComponent / BeginPlay / EndPlay / UninitializeComponent.
	// On the entity path they are called from other places (being refactored) at similar stages

	// Creates the objects that live as long as this backend: the UChaosMoverSimulation (handed to the mover
	// component), the null mode and immediate transition helpers. Also records what the simulation needs to know
	// from the start: whether physics is async, the owner's physics replication mode, and the initial transform.
	// Nothing touches the physics scene yet, that part is postponed to StartBackend
	CHAOSMOVER_API virtual void InitializeBackend();

	// Mirror of InitializeBackend. Destroys the actor path's UNetworkPhysicsComponent (if one was created), and drops
	// the input/state handler if it was never handed over (see InputStateHandler). Expects StopBackend to have run.
	CHAOSMOVER_API virtual void UninitializeBackend();

	// Puts the backend into play: creates the physics-side objects (constraints on the controlled body), registers
	// with UChaosMoverSubsystem so the async callback starts driving ProduceInputData / ConsumeOutputData, and
	// starts watching the updated component's physics state. Requires the controlled body to be in the scene;
	// subclasses that cannot guarantee that at this point defer the physics creation and finish later.
	CHAOSMOVER_API virtual void StartBackend();

	// Mirror of StartBackend: tears down the simulation's runtime state, destroys the physics-side objects,
	// stops watching the updated component and unregisters from the subsystem. After this the backend no longer
	// ticks, but it still exists and can be uninitialized.
	CHAOSMOVER_API virtual void StopBackend(EEndPlayReason::Type EndPlayReason);

	// Actor path only.
	// Called by UChaosMoverBackendComponent after InitializeBackend() to create and wire the
	// UNetworkPhysicsComponent for the registered actor-component path. Not called for entity-path
	// subclasses. Does nothing unless InitializeBackend() created a simulation (game worlds only).
	CHAOSMOVER_API void InitActorNetworkPhysics();

	// Called by entity-path subclasses after InitializeBackend() to create the input/state handler that
	// WireNetworkPhysicsComponent hands over to their network physics component. Not called for the actor path.
	CHAOSMOVER_API void CreateInputStateHandler();

	// Call to directly establish what the simulation controls (in cases where it's not the MoverComponent's UpdatedComponent)
	CHAOSMOVER_API void SetUpdatedObjectOverride(const TScriptInterface<IPhysicsBodyInstanceOwnerResolver>& InUpdatedObjectOverride);

	// Tells the backend which UMoverComponent it serves. Must be called before InitializeBackend: that is where the
	// simulation is created and handed to the mover, and GetMoverComponent() checks for a valid pointer. On the actor
	// path UChaosMoverBackendComponent finds the mover on its owner and calls this from InitializeComponent; on the
	// entity path UVerseCharacterMoverComponent::SetBackend calls it when the pre-created backend is injected.
	CHAOSMOVER_API void SetMoverComponent(UMoverComponent* InMover);

	CHAOSMOVER_API virtual void ResetSimulation() override;

	// --------------------------------------------------------------------------------------------
	// END OF Lifecycle functions 
	// --------------------------------------------------------------------------------------------

	CHAOSMOVER_API UChaosMoverSimulation* GetSimulation();
	CHAOSMOVER_API const UChaosMoverSimulation* GetSimulation() const;

	CHAOSMOVER_API virtual void ProduceInputData(int32 PhysicsStep, int32 NumSteps, const FMoverTimeStep& TimeStep, UE::ChaosMover::FSimulationInputData& InputData);
	CHAOSMOVER_API virtual void ConsumeOutputData(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationOutputData& OutputData);
	CHAOSMOVER_API virtual void FinalizeFrame(double ResultsTimeInMs);
	CHAOSMOVER_API virtual void OnSimulationRollback(const FMoverSyncState& NewSyncState, const FMoverTimeStep& NewBaseTimeStep, const FMoverTimeStep& InPreRollbackTimeStep) override;

	// Returns true when this machine should generate simulation inputs locally (Autonomous Proxy character on a client or NPC on a server).
	CHAOSMOVER_API virtual bool IsLocallyControlled() const;

	// Returns true when a remote machine controls the body, which is the server's view of a client's pawn.
	// Reads the owning pawn's controller. Backends whose owner is not a pawn override this.
	CHAOSMOVER_API virtual bool IsRemotelyControlled() const;

	CHAOSMOVER_API virtual UWorld* GetWorld() const override;

	// Game-thread access to the controlled body's owner, including any updated object override.
	CHAOSMOVER_API IPhysicsBodyInstanceOwner* GetPhysicsBodyInstanceOwner() const;

	const FMoverTimeStep& GetPreRollbackTimeStep() const { return PreRollbackTimeStep; }

protected:
	// Returns the FAsyncNetworkPhysicsComponent backing this backend's ring buffer, or null.
	// Subclasses that eliminate UNetworkPhysicsComponent override this to return their own.
	CHAOSMOVER_API virtual FAsyncNetworkPhysicsComponent* GetAsyncNetworkPhysicsComponent() const;

	// Creates the ChaosMover-typed input and state helpers. Called internally by WireNetworkPhysicsComponent.
	CHAOSMOVER_API static void CreateNetworkPhysicsDataHelpers(
		TUniquePtr<FNetworkPhysicsDataHelper>& OutInputHelper,
		TUniquePtr<FNetworkPhysicsDataHelper>& OutStateHelper);

	// Gives InNetworkPhysicsComponent everything it needs to replicate this backend: the input and state helpers that
	// know the ChaosMover data types, and the input/state handler the worker thread calls on every physics step.
	//
	// Note that the handler is moved, not shared. After this call the component owns it and InputStateHandler is
	// null. That is deliberate: the handler has to stay alive until no physics step can call it anymore, and only the
	// component can promise that, because it is the one that unregisters the async component and can release the
	// handler on the worker thread afterwards. This backend may be torn down while a step is still running.
	template<typename NetworkPhysicsComponentType>
	void WireNetworkPhysicsComponent(NetworkPhysicsComponentType* InNetworkPhysicsComponent, UWorld* World)
	{
		// No handler means CreateInputStateHandler decided this backend is not networked (standalone, prediction off,
		// synchronous physics), or the handler was already handed over. Either way there is nothing to wire.
		if (!InputStateHandler)
		{
			return;
		}

		TUniquePtr<FNetworkPhysicsDataHelper> InputHelper, StateHelper;
		CreateNetworkPhysicsDataHelpers(InputHelper, StateHelper);
		// Remember which handler is ours so UninitializeBackend can ask for exactly that one to be detached.
		WiredInputStateHandler = InputStateHandler;
		InNetworkPhysicsComponent->SetupPhysicsDataHistory(MoveTemp(InputStateHandler), MoveTemp(InputHelper), MoveTemp(StateHelper), World);
	}

	CHAOSMOVER_API virtual void InitSimulation();
	CHAOSMOVER_API virtual void DeinitSimulation();
	CHAOSMOVER_API virtual void CreatePhysics();
	CHAOSMOVER_API virtual void DestroyPhysics();

	CHAOSMOVER_API void CreateCharacterGroundConstraint();
	CHAOSMOVER_API void DestroyCharacterGroundConstraint();

	CHAOSMOVER_API void CreateActuationConstraint();
	CHAOSMOVER_API void DestroyActuationConstraint();

	CHAOSMOVER_API virtual void GenerateInput(const FMoverTimeStep& TimeStep, UE::ChaosMover::FSimulationInputData& InputData);
	CHAOSMOVER_API virtual void GenerateServerInput(const FMoverTimeStep& TimeStep, UE::ChaosMover::FSimulationInputData& InputData);

	// The mover this backend serves. Required (checked) from SetMoverComponent through every init and per-step call;
	// only StopBackend and UninitializeBackend tolerate it being gone, by reading MoverComponent directly.
	CHAOSMOVER_API UMoverComponent& GetMoverComponent() const;
	CHAOSMOVER_API Chaos::FPhysicsSolver* GetPhysicsSolver() const;
	CHAOSMOVER_API Chaos::FPhysicsObject* GetPhysicsObject() const;
	CHAOSMOVER_API Chaos::FPBDRigidParticle* GetControlledParticle() const;

	UFUNCTION()
	CHAOSMOVER_API virtual void HandleUpdatedComponentPhysicsStateChanged(UPrimitiveComponent* ChangedComponent, EComponentPhysicsStateChange StateChange);

	// Used when the controller changes (to react to role changes for instance)
	UFUNCTION()
	CHAOSMOVER_API void HandleOwningPawnControllerChanged_Server(APawn* OwnerPawn, AController* OldController, AController* NewController);

	// Mover Component this backend is associated with.
	TWeakObjectPtr<UMoverComponent> MoverComponent;

	TSubclassOf<UChaosMoverSimulation> SimulationClass;

	// Actor path only: the UNetworkPhysicsComponent that replicates this backend's inputs, states and sim actions and
	// owns its FAsyncNetworkPhysicsComponent. Created in InitActorNetworkPhysics and destroyed in UninitializeBackend.
	// Null on the entity path, where verse::network_physics_component plays that role through 
	// GetAsyncNetworkPhysicsComponent / IsLocallyControlled; see CanNetworkSimActions for the part the entity path
	// does not cover yet.
	UPROPERTY(Transient)
	TObjectPtr<UNetworkPhysicsComponent> NetworkPhysicsComponent;

	// True when this backend has a channel to replicate sim actions (layered moves, layered move instances and
	// instant movement effects networked as FNetworkPhysicsActionPayload). Only the actor path has one today.
	// TODO: the entity path has no sim-action channel. verse::network_physics_component would need an action
	// history of its own (replicated struct + Iris shim, enqueue API, action handler marshalled to the worker thread)
	// and this would become a virtual. Until then the entity path always takes the input-injection branch, whatever
	// the ChaosMover.Networking.*WithSimActions CVars say.
	bool CanNetworkSimActions() const { return NetworkPhysicsComponent != nullptr; }

	// Input/state handler (a FChaosMoverInputStateHandler), created by CreateInputStateHandler for entity-path backends.
	// Held only until WireNetworkPhysicsComponent moves it to the network physics component; null afterwards.
	// Ownership goes to that component because the worker thread calls the handler on every physics step: the
	// component can release it on the worker thread after unregistering its async component, whereas this backend
	// can be torn down while a step that still uses the handler is in flight.
	TSharedPtr<INetworkPhysicsInputState_Internal> InputStateHandler;

	// The handler WireNetworkPhysicsComponent handed over, kept weakly so teardown can name it. Null if never wired.
	TWeakPtr<INetworkPhysicsInputState_Internal> WiredInputStateHandler;

	UPROPERTY(Transient)
	TObjectPtr<UNullMovementMode> NullMovementMode;

	UPROPERTY(Transient)
	TObjectPtr<UImmediateMovementModeTransition> ImmediateModeTransition;

	UPROPERTY(Transient)
	TObjectPtr<UChaosMoverSimulation> Simulation;

	UE::Mover::FSimulationOutputRecord SimOutputRecord;

	// Last forward-simulated (non-resim) timestep simulated before the latest rollback; passed as PreRollbackTimeStep in OnSimulationRollback.
	FMoverTimeStep PreRollbackTimeStep;

	// Character ground constraint, for moving on ground like characters
	TUniquePtr<Chaos::FCharacterGroundConstraint> CharacterGroundConstraint;

	// General purpose joint constraint, for moving the controlled component physically
	FPhysicsConstraintHandle ActuationConstraintHandle;
	FConstraintInstance ActuationConstraintInstance;
	FPhysicsUserData ActuationConstraintPhysicsUserData;

	FTransform TransformOnInit;
	// The owner's physics replication mode as it was before any simulation ran; restored when the simulation goes active again.
	EPhysicsReplicationMode PhysicsRepModeOnInit = EPhysicsReplicationMode::Default;

	bool bIsUsingAsyncPhysics = false;
	bool bWantsDestroySim = false;
	bool bWantsCreateSim = true;

	// Transfers queued instant movement effects from the simulation to the simulation input (via networked input or local sim input).
	void InjectInstantMovementEffectsIntoSim(UE::ChaosMover::FSimulationInputData& OutInputData);

	// Transfers the given instant movement effects to the (networked) simulation input.
	// This is used in the input producing case.
	void InjectInstantMovementEffectsIntoInput(UE::ChaosMover::FSimulationInputData& OutInputData, const TArray<FScheduledInstantMovementEffect>& Effects);

	// Transfers the given instant movement effects to the simulation directly, bypassing the networked input.
	// This is used in the non input producing case.
	void InjectInstantMovementEffectsIntoLocalSimInput(const TArray<FScheduledInstantMovementEffect>& Effects);

	// Routes the given instant movement effects through the UNetworkPhysicsComponent sim action system using
	// Proposed auth style. Called by InjectInstantMovementEffectsIntoSim when
	// ChaosMover.Networking.NetworkInstantMovementEffectsWithSimActions is true.
	// All roles independently enqueue the same action (having detected the condition from GetLastInputCmd() in PostSim).
	void InjectInstantMovementEffectsAsActions(const TArray<FScheduledInstantMovementEffect>& Effects);

	// Transfers queued layered moves from the simulation to the simulation input (via networked input or local sim input).
	void InjectLayeredMovesIntoSim(UE::ChaosMover::FSimulationInputData& OutInputData);

	// Transfers the given layered moves to the (networked) simulation input.
	// This is used in the input producing case.
	void InjectLayeredMovesIntoInput(UE::ChaosMover::FSimulationInputData& OutInputData, const TArray<FScheduledLayeredMove>& Moves);

	// Transfers the given layered moves to the simulation directly, bypassing the networked input.
	// This is used in the non input producing case.
	void InjectLayeredMovesIntoLocalSimInput(const TArray<FScheduledLayeredMove>& Moves);

	// Routes the given layered moves through the UNetworkPhysicsComponent sim action system using Proposed auth style.
	// Called by InjectLayeredMovesIntoSim when ChaosMover.Networking.NetworkMovesWithSimActions is true.
	// All roles independently enqueue the same action (having detected the condition from GetLastInputCmd() in PostSim).
	void InjectLayeredMovesAsActions(const TArray<FScheduledLayeredMove>& Moves);

	// Called from the game thread: enqueue a FLayeredMoveInstance into the simulation-level queue for injection on the next tick.
	CHAOSMOVER_API void QueueLayeredMoveInstance(TSharedPtr<FLayeredMoveInstance> Move);

	// Transfers queued FLayeredMoveInstance moves from the simulation to the simulation input (via networked input or local sim input).
	void InjectLayeredMoveInstancesIntoSim(UE::ChaosMover::FSimulationInputData& OutInputData);

	// Transfers the given scheduled FLayeredMoveInstance moves to the (networked) simulation input.
	void InjectLayeredMoveInstancesIntoInput(UE::ChaosMover::FSimulationInputData& OutInputData, const TArray<FChaosScheduledLayeredMoveInstance>& ScheduledInstances);

	// Transfers the given scheduled FLayeredMoveInstance moves to the simulation directly, bypassing networked input.
	void InjectLayeredMoveInstancesIntoLocalSimInput(const TArray<FChaosScheduledLayeredMoveInstance>& ScheduledInstances);

	// Routes the given scheduled FLayeredMoveInstance activations through the UNetworkPhysicsComponent sim action system using
	// Proposed auth style. Called by InjectLayeredMoveInstancesIntoSim when
	// ChaosMover.Networking.NetworkMovesWithSimActions is true.
	// All roles independently enqueue the same action (having detected the condition from GetLastInputCmd() in PostSim).
	void InjectLayeredMoveInstancesAsActions(const TArray<FChaosScheduledLayeredMoveInstance>& ScheduledInstances);

private:

	void ConvertToSerializable(const TArray<FScheduledInstantMovementEffect>& ScheduledInstantMovementEffects, FChaosNetInstantMovementEffectsQueue& OutNetInstantMovementEffectsQueue);
	void ConvertToSerializable(const TArray<FScheduledLayeredMove>& ScheduledLayeredMoves, FChaosNetLayeredMovesQueue& OutNetLayeredMovesQueue);
	void ConvertToSerializable(const TArray<FChaosScheduledLayeredMoveInstance>& ScheduledMoveInstances, FChaosNetLayeredMoveInstancesQueue& OutNetQueue);

	// Removes past-due layered move entries from LocalSimInput so stale moves are not re-marshalled to the simulation
	// on every tick. Called on the game thread once per ProduceInputData, before the inject calls.
	void CullPastDueLocalSimInputMoves();

	// Returns the next unique ID used to prevent multiple application of the same sim command
	uint8 GetNextUniqueSimCommandID();
	
	// Unique ID counter for sim commands.
	// Unique IDs need to be generated because input can be repeated and we need to prevent multiple application of a given command only queued once.
	uint8 NextUniqueSimCommandID = 0xFF;
	
	/** Manually established object for the sim to act on instead of the MoverComp's UpdatedComponent */
	UPROPERTY(Transient)
	TScriptInterface<IPhysicsBodyInstanceOwnerResolver> UpdatedObjectOverride;
};
