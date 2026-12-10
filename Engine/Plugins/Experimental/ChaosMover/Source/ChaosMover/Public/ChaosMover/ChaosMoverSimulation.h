// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Chaos/Declares.h"
#include "ChaosMover/MoverDataCollectionHistory.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/ChaosMoverStateMachine.h"
#include "ChaosMover/ChaosMoverSimulationBehavior.h"
#include "ChaosMover/PathedMovement/ChaosPathedMovementTypes.h"
#include "MoveLibrary/FloorQueryUtils.h"

#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverTypes.h"
#include "MoverSimulation.h"
#include "Physics/NetworkPhysicsComponent.h"
#include "ChaosMover/ChaosMoverActionTypes.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "ChaosMoverSimulation.generated.h"

namespace Chaos
{
	class FCharacterGroundConstraintHandle;
	class FPBDJointConstraintHandle;
	class FCollisionContactModifier;
}

struct FChaosMoverPredictionStateBackup
{
	TOptional<FFloorCheckResult> BlackboardLastFloorResult;
	TOptional<FWaterCheckResult> BlackboardLastWaterResult;
	TOptional<UE::ChaosMover::FGroundDynamicsInfo> BlackboardGroundDynamicsInfo;
};

UCLASS(MinimalAPI, BlueprintType)
class UChaosMoverSimulation : public UMoverSimulation, public INetworkPhysicsActionHandler_Internal
{
	GENERATED_BODY()

public:
#if !NO_LOGGING
	// Mover Gameplay Tag Logging
	FString DebugOwnerName;
	FString DebugOwnerRole;
#endif

	CHAOSMOVER_API UChaosMoverSimulation();

	// Returns the local simulation input MoverDataCollection, to read local non networked data passed to the simulation by the gameplay thread
	UFUNCTION(BlueprintPure, Category = Mover)
	CHAOSMOVER_API const FMoverDataCollection& GetLocalSimInput() const;

	// Returns the local simulation input MoverDataCollection, to pass local non networked data to the simulation
	// Only available from the gameplay thread
	UFUNCTION(BlueprintPure, Category = Mover)
	CHAOSMOVER_API FMoverDataCollection& GetLocalSimInput_Mutable();

	CHAOSMOVER_API TWeakObjectPtr<const UBaseMovementMode> GetCurrentMovementMode() const;
	CHAOSMOVER_API TWeakObjectPtr<UBaseMovementMode> GetCurrentMovementMode_Mutable();
	CHAOSMOVER_API TWeakObjectPtr<const UBaseMovementMode> FindMovementModeByName(const FName& Name) const;
	CHAOSMOVER_API TWeakObjectPtr<UBaseMovementMode> FindMovementModeByName_Mutable(const FName& Name);
	CHAOSMOVER_API bool HasMovementMode(const FName& Name) const;
	CHAOSMOVER_API void QueueNextMovementMode(FName ModeName);

	UFUNCTION(BlueprintCallable, CustomThunk, Category = Mover, meta = (CustomStructureParam = "EffectAsRawData", AllowAbstract = "false", DisplayName = "Queue Instant Movement Effect"))
	void K2_QueueInstantMovementEffect(UPARAM(DisplayName = "Instant Movement Effect") const int32& EffectAsRawData);
	DECLARE_FUNCTION(execK2_QueueInstantMovementEffect);

	// Queue an Instant Movement Effect to take place at the end of this frame or start of the next subtick - whichever happens first
	CHAOSMOVER_API void QueueInstantMovementEffect_Internal(TSharedPtr<FInstantMovementEffect> InstantMovementEffect, bool bShouldRollBack = true);
	// Queue a scheduled instant movement effect
	CHAOSMOVER_API void QueueInstantMovementEffect_Internal(const FScheduledInstantMovementEffect& ScheduledInstantMovementEffect, bool bShouldRollBack = true);
	// Queue an effect from inside the simulation tick for the current frame, rolled back with the simulation
	CHAOSMOVER_API virtual void QueueInstantMovementEffect_Internal(const FMoverTimeStep& TimeStep, TSharedPtr<FInstantMovementEffect> Effect) override;

	UFUNCTION(BlueprintCallable, CustomThunk, Category = Mover, meta = (CustomStructureParam = "LayeredMoveAsRawData", AllowAbstract = "false", DisplayName = "Queue Layered Move"))
	void K2_QueueLayeredMove(UPARAM(DisplayName = "Layered Move") const int32& LayeredMoveAsRawData);
	DECLARE_FUNCTION(execK2_QueueLayeredMove);

	// Queue a Layered Move to take place at the end of this frame or start of the next subtick - whichever happens first
	CHAOSMOVER_API void QueueLayeredMove_Internal(TSharedPtr<FLayeredMoveBase> LayeredMove, bool bShouldRollBack = true);
	// Queue a scheduled layered move
	CHAOSMOVER_API void QueueLayeredMove_Internal(const FScheduledLayeredMove& ScheduledLayeredMove, bool bShouldRollBack = true);

	// Queue a FLayeredMoveInstance activation. The instance is bound to the registered logic of MoveLogicClass when it is flushed into the sync state.
	CHAOSMOVER_API void QueueLayeredMoveInstance_Internal(TSubclassOf<ULayeredMoveLogic> MoveLogicClass, TSharedRef<FLayeredMoveInstancedData> Data, bool bShouldRollBack = true);


	UFUNCTION(BlueprintCallable, CustomThunk, Category = Mover, meta = (CustomStructureParam = "MoveAsRawData", AllowAbstract = "false", DisplayName = "Queue Movement Modifier"))
	CHAOSMOVER_API FMovementModifierHandle K2_QueueMovementModifier(UPARAM(DisplayName = "Movement Modifier") const int32& MoveAsRawData);
	DECLARE_FUNCTION(execK2_QueueMovementModifier);

	// Queue a Movement Modifier to start during the next simulation frame.
	CHAOSMOVER_API FMovementModifierHandle QueueMovementModifier(TSharedPtr<FMovementModifierBase> Modifier) override;

	// Find movement modifier by type (returns the first modifier it finds). Returns nullptr if the modifier couldn't be found
	CHAOSMOVER_API const FMovementModifierBase* FindMovementModifierByType(const UScriptStruct* DataStructType) const;

	/** Find a movement modifier of a specific type in this components movement modifiers. If not found, null will be returned. */
	template <typename ModifierT = FMovementModifierBase UE_REQUIRES(std::is_base_of_v<FMovementModifierBase, ModifierT>)>
	const ModifierT* FindMovementModifierByType() const { return static_cast<const ModifierT*>(FindMovementModifierByType(ModifierT::StaticStruct())); }


	UFUNCTION(BlueprintCallable, Category = Mover)
	CHAOSMOVER_API void CancelModifierFromHandle(FMovementModifierHandle ModifierHandle) override;

	/**
	* Queue an instanced movement modifier from inside the simulation (movement modes, transitions), to start at the next substep.
	* Unlike QueueInstancedMovementModifier, which takes game thread requests, this goes straight to the state machine and is rolled
	* back with the simulation. Physics thread only. Returns an invalid handle if the request is rejected.
	*/
	CHAOSMOVER_API FMoverInstanceHandle QueueInstancedMovementModifier_Internal(const FQueueInstancedMovementModifierParams& Params);

	/** Cancel an instanced movement modifier from inside the simulation. Physics thread only. */
	CHAOSMOVER_API void CancelInstancedMovementModifier_Internal(const FMoverInstanceHandle& Handle);

	/** Cancel instanced movement modifiers reporting the tag, from inside the simulation. Physics thread only. */
	CHAOSMOVER_API void CancelInstancedMovementModifiersWithTag_Internal(FGameplayTag TagToCancel, bool bRequireExactMatch = false);

	UFUNCTION(BlueprintPure, Category = Mover, meta = (Keywords = "HasTag"))
	CHAOSMOVER_API bool HasGameplayTag(FGameplayTag TagToFind, bool bExactMatch) const;

	ENetRole GetLocalRole() const { return OwnerLocalRole; }

	// Updates the owner's local role after Init, for owners whose role changes at runtime (possession). Game thread.
	CHAOSMOVER_API void SetOwnerLocalRole(ENetRole InRole);

	// Who this simulation is, for log messages: owner name, server/client/standalone and the owner's role (AP, SP,
	// remotely or locally controlled on the server). The step form adds the server frame and whether the step is a
	// resimulation. Behind CHAOSMOVER_STEP_LOGF and CHAOSMOVER_OWNER_LOGF (ChaosMoverLog.h), which append it to a message.
	CHAOSMOVER_API FString DescribeNetContext() const;
	CHAOSMOVER_API FString DescribeNetContext(const FMoverTimeStep& TimeStep) const;

	bool IsUsingAsyncPhysics() const { return bIsUsingAsyncPhysics; }

	CHAOSMOVER_API bool ShouldResim() const;

	struct FInitParams
	{
		TMap<FName, TWeakObjectPtr<UBaseMovementMode>> ModesToRegister;
		TArray<TWeakObjectPtr<UBaseMovementModeTransition>> TransitionsToRegister;
		FMoverSyncState InitialSyncState;
		FName StartingMovementMode = NAME_None;
		TWeakObjectPtr<UNullMovementMode> NullMovementMode = nullptr;
		TWeakObjectPtr<UImmediateMovementModeTransition> ImmediateModeTransition = nullptr;
		FTransform TransformOnInit = FTransform::Identity;
		Chaos::FCharacterGroundConstraintHandle* CharacterGroundConstraintHandle = nullptr;
		Chaos::FPBDJointConstraintHandle* ActuationConstraintHandle = nullptr;
		Chaos::FKinematicGeometryParticleHandle* ActuationConstraintEndPointParticleHandle = nullptr;
		Chaos::FConstPhysicsObjectHandle PhysicsObject = nullptr;
		Chaos::FPhysicsSolver* Solver = nullptr;
		UWorld* World = nullptr;
		bool bIsUsingAsyncPhysics = true;
		ENetRole OwnerLocalRole = ENetRole::ROLE_None;
		FString OwnerActorName;
		EPhysicsReplicationMode InitialPhysicsRepMode = EPhysicsReplicationMode::Default;
	};

	CHAOSMOVER_API void Init(const FInitParams& InitParams);
	CHAOSMOVER_API void Deinit();

	CHAOSMOVER_API void ProcessInputs(int32 PhysicsStep, const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationInputData& InputData);
	CHAOSMOVER_API void SimulationTick(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationInputData& InputData, UE::ChaosMover::FSimulationOutputData& OutputData);
	CHAOSMOVER_API void ModifyContacts(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationInputData& InputData, const UE::ChaosMover::FSimulationOutputData& OutputData, Chaos::FCollisionContactModifier& Modifier);


	// INetworkPhysicsActionHandler_Internal: receives scheduled actions enqueued via UNetworkPhysicsComponent::EnqueueScheduledAction_External.
	// Dispatches to typed handlers based on the action payload type.
	CHAOSMOVER_API virtual void ApplyAction_Internal(const TInstancedStruct<FNetworkPhysicsActionPayload>& ActionInstance) override;

	CHAOSMOVER_API void ApplyNetInputData(const FMoverInputCmdContext& InNetInputCmd);
	CHAOSMOVER_API void BuildNetInputData(FMoverInputCmdContext& OutNetInputCmd) const;
	CHAOSMOVER_API void ApplyNetStateData(const FMoverSyncState& InNetSyncState);
	CHAOSMOVER_API void BuildNetStateData(FMoverSyncState& OutNetSyncState) const;

	// Movement modes can be relative to a basis transform, which can change at runtime
	// Returns the movement basis transform, for movement relative to it
	CHAOSMOVER_API virtual const FTransform& GetMovementBasisTransform() const;
	// Sets the movement basis transform, for movement relative to it
	CHAOSMOVER_API virtual void SetMovementBasisTransform(const FTransform& InMovementBasisTransform);

	//~ Debugging Util functions
	// Collection for holding extra debug data, that will be sent to the Chaos Visual Debugger for debugging
	UFUNCTION(BlueprintPure, Category = Mover)
	CHAOSMOVER_API FMoverDataCollection& GetDebugSimData();
	//~ End of Debugging Util functions

protected:
	// Runs before each step and updates the start state from the character's physics body.
	// Between two steps, the physics solver may have moved the body: collisions with other bodies, constraints, or a
	// correction from the server. So the body is not necessarily where the last step left it.
	// This function:
	// - Copies the body's current position, rotation and velocities into the start state.
	// - Clears the movement base. The step finds it again.
	// - Sets the step's up direction from the game thread input.
	CHAOSMOVER_API virtual void PrepareStartData(const FMoverTimeStep& TimeStep, FMoverTickStartData& StartData) override;

	CHAOSMOVER_API virtual void DoSimulationTick(const FMoverTimeStep& TimeStep, FMoverTickStartData& StartData, FMoverTickEndData& EndData) override;

	// Run the state machine on every step, whatever the operational mode:
	// - An inactive simulation still keeps its movement modes up to date while something else drives the body.
	// - The state machine records mode changes in the rollback blackboard, so every step needs a blackboard frame.
	virtual bool RunsStepWhileInactive() const override { return true; }

	CHAOSMOVER_API virtual void OnInit();
	CHAOSMOVER_API virtual void OnDeinit();

	/** The simulation ticks on the physics thread, so it only runs modifier logic that supports async execution. */
	CHAOSMOVER_API virtual bool CanRunModifierLogic(const UMovementModifierLogic& Logic) const override;

	CHAOSMOVER_API virtual void OnPreSimulationTick(FChaosMoverPreSimContext& Context);
	CHAOSMOVER_API virtual void OnSimulationTick(const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartData, FMoverTickEndData& EndData);
	CHAOSMOVER_API virtual void OnPostSimulationTick(FChaosMoverPostSimContext& Context);
	CHAOSMOVER_API virtual void OnModifyContacts(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationInputData& InputData, const UE::ChaosMover::FSimulationOutputData& OutputData, Chaos::FCollisionContactModifier& Modifier);
	CHAOSMOVER_API virtual void OnSimulationRollback(const FMoverTimeStep& NewTimeStep, const FMoverSyncState& PrevSyncState);

	CHAOSMOVER_API virtual void ProcessSimulationEvent(const FMoverSimulationEventData& ModeChangedData) override;
	CHAOSMOVER_API virtual void OnMovementModeChanged(const FMovementModeChangedEventData& ModeChangedData);

	/** Called when the operational mode changes (Active <-> ExternalControl, etc.). */
	CHAOSMOVER_API virtual void OnOperationalModeChanged(EMoverOperationalMode OldMode, EMoverOperationalMode NewMode) override;

	// Trajectory Prediction
	CHAOSMOVER_API void BackupState(FChaosMoverPredictionStateBackup& Out) const;
	CHAOSMOVER_API void RestoreState(const FChaosMoverPredictionStateBackup& In);
	CHAOSMOVER_API void DoPredictTrajectory(const FMoverTimeStep& TimeStep, const FMoverInputCmdContext& InputCmd, const FMoverSyncState& StartSyncState, const FMoverAuxStateContext& AuxState, const FChaosMoverTrajectoryPredictionInputs& PredInputs, FMoverDataCollection& OutAdditionalOutputData) const;

public:
	// Predicts the trajectory by calling the current mode's GenerateMove repeatedly, one physics step at a time, up to
	// the requested horizon.
	// Writes the result as FChaosMoverPredictedTrajectoryData into OutAdditionalOutputData. The simulation state is
	// saved before the prediction and restored after it.
	CHAOSMOVER_API void PredictTrajectory(const FMoverTimeStep& TimeStep, const FMoverInputCmdContext& InputCmd, const FMoverSyncState& StartSyncState, const FMoverAuxStateContext& AuxState, const FChaosMoverTrajectoryPredictionInputs& PredInputs, FMoverDataCollection& OutAdditionalOutputData);

	// Teleportation (internal functions)
	// Attempt to teleport. This will first check CanTeleport and broadcast simulation events to indicate success or failure.
	CHAOSMOVER_API virtual void AttemptTeleport(const FMoverTimeStep& TimeStep, const FTransform& TargetTransform, bool bUseActorRotation, FMoverSyncState& OutputState) override;
protected:
	// Whether the teleport can happen (does the movement mode allow it? Do we fit at the target transform?)
	CHAOSMOVER_API virtual bool CanTeleport(const FTransform& TargetTransform, bool bUseActorRotation, const FMoverSyncState& SyncState);
	// Actually perform the teleport
	CHAOSMOVER_API virtual void Teleport(const FTransform& TargetTransform, const FMoverTimeStep& TimeStep, FMoverSyncState& OutputState);

public:
	// Trace mover data to Chaos Visual Debugger
	CHAOSMOVER_API void TraceMoverData(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationOutputData& OutputData);

	const FMoverSyncState& GetCurrentSyncState() const { return CurrentState.SyncState; }

	// Local simulation state: per-frame, never replicated. The step writes this frame's collection and reads the previous frame's.
	FMoverDataCollection& GetLocalSimState_Mutable() { return LocalSimStateHistory.Current(); }
	const FMoverDataCollection& GetLocalSimState() const { return LocalSimStateHistory.Current(); }
	const FMoverDataCollection& GetPreviousLocalSimState() const { return LocalSimStateHistory.Previous(); }

	// Physics state accessors -- callable from IChaosMoverSimulationTickInterface implementations.
	CHAOSMOVER_API Chaos::FPBDRigidParticleHandle* GetControlledParticle() const;
	CHAOSMOVER_API Chaos::FCharacterGroundConstraintHandle* GetCharacterGroundConstraintHandle() const;
	CHAOSMOVER_API Chaos::FPBDJointConstraintHandle* GetActuationConstraintHandle() const;
	CHAOSMOVER_API bool IsNonResimSimProxy() const;

	// Object state -- callable from IChaosMoverSimulationTickInterface implementations
	// (e.g. executor classes that need to switch the particle between dynamic and kinematic).
	CHAOSMOVER_API void SetControlledParticleDynamic();
	CHAOSMOVER_API void SetControlledParticleKinematic();
	CHAOSMOVER_API bool IsControlledParticleDynamic() const;
	CHAOSMOVER_API bool IsControlledParticleKinematic() const;

	// Constraint enable helpers -- called by IChaosMoverSimulationTickInterface implementations
	// to re-enable the constraint after the simulation disables it upfront each tick.
	CHAOSMOVER_API void EnableCharacterGroundConstraint();
	CHAOSMOVER_API void EnableActuationConstraint();

	// Target transform for the actuation joint -- callable from pathed movement mode.
	CHAOSMOVER_API void SetActuationTargetTransform(const FTransform& TargetTransform);

protected:
	// Character ground constraint
	CHAOSMOVER_API void DisableCharacterGroundConstraint();
	CHAOSMOVER_API bool IsCharacterGroundConstraintEnabled() const;

	// General purpose actuation joint constraint
	CHAOSMOVER_API void DisableActuationConstraint();
	CHAOSMOVER_API bool IsActuationConstraintEnabled() const;
	CHAOSMOVER_API void TeleportActuationTarget(const FTransform& TargetTransform, bool AlsoTeleportControlledParticle = false);
	
	FMoverTickStartData CurrentState;

	// See GetLocalSimState
	FMoverDataCollectionHistory LocalSimStateHistory;
	// Data internal to the simulation
	FMoverDataCollection InternalSimData;
	// Local input data, usually sent by the gameplay side locally, that is not expected to differ from that on the server so doesn't warrant networking
	FMoverDataCollection LocalSimInput;
	// Debug Data collection, sent to Chaos Visual Debugger when Trace Extra Sim Debug Data is selected
	FMoverDataCollection DebugSimData;

	// Movement mode state machine
	UE::ChaosMover::FMoverStateMachine StateMachine;

	// Controlled physics object
	Chaos::FConstPhysicsObjectHandle PhysicsObject = nullptr;
	// Proxy handle for the controlled particle, kept for teardown safety: holds a shared ref to the
	// proxy timestamp so GetControlledParticle() can detect proxy destruction without going through
	// the proxy's own SyncTimestamp (which may be null mid-teardown).
	Chaos::FPhysicsProxyHandle ControlledParticleProxyHandle;

	// Character ground constraint, specifically for moving on ground like characters
	Chaos::FCharacterGroundConstraintHandle* CharacterGroundConstraintHandle = nullptr;

	// General purpose actuation joint constraint
	Chaos::FPBDJointConstraintHandle* ActuationConstraintHandle = nullptr;
	Chaos::FKinematicGeometryParticleHandle* ActuationConstraintEndPointParticleHandle= nullptr;
	
	// Some movement modes are relative to a movement basis transform, stored here
	FTransform MovementBasisTransform = FTransform::Identity;

	Chaos::FPhysicsSolver* Solver = nullptr;
	UWorld* World = nullptr;

private:
	void FinalizeStepOutput(const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, FMoverDataCollection& AdditionalOutputData);
	void UpdateMontageOutput(const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, FMoverDataCollection& AdditionalOutputData);
	void UpdateEvents(const FMoverTimeStep& TimeStep, UE::ChaosMover::FSimulationOutputData& OutputData);

	FMoverInputCmdContext NetInputCmd;
	FMoverSyncState NetSyncState;


	// Dedup record of events sent to the GT during the forward sim, used to suppress duplicate
	// re-emission during resimulation. Only contains events with bReEmitOnResim=false; events
	// that opt into re-emission are never added here and always pass through resim unchanged.
	TArray<TSharedPtr<FMoverSimulationEventData>> ProcessedEvents;

	bool bInputCmdOverridden = false;
	bool bSyncStateOverridden = false;
	bool bIsUsingAsyncPhysics = true;

	int32 InternalServerFrame = 0;
	// The server frame that last copied InputData into CurrentState.
	// Later substeps of the same frame keep the input in CurrentState instead of copying the game thread input again.
	int32 LastInputConsumedServerFrame = INDEX_NONE;
	// Set by ProcessInputs when it writes a network override into CurrentState.InputCmd.
	// Tells SimulationTick not to overwrite that override with the game thread input from InputData.
	bool bNetInputCmdInCurrentState = false;
	bool bInitialized = false;

	// Cached from UChaosMoverSubsystem during OnInit (GT). Read on the worker thread
	// each frame. Safe because behaviors are fixed at startup and the subsystem
	// outlives all simulations in the world. nullptr if no subsystem is available.
	const TArray<FChaosMoverBehaviorEntry>* CachedBehaviors = nullptr;
	ENetRole OwnerLocalRole = ENetRole::ROLE_None;
	FString OwnerActorName;

	// Keeps track of the replication mode prior to our movement simulation becoming inactive, so it can be restored
	EPhysicsReplicationMode LastPhysicsRepModeToRestore = EPhysicsReplicationMode::Default;
};
