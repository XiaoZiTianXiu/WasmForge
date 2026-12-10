// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "MoveLibrary/MovementUtilsTypes.h"
#include "MoverSimulationExtensionLibrary.h"
#include "MoverTypes.h"
#include "Templates/SubclassOf.h"
#include "MovementModifierLogic.generated.h"

#define UE_API MOVER_API

class FScopedMovementModifierLogicContext;
class IMoveProposer;
struct FMoverSimContext;
struct FMoverTimeStep;
struct FMoverTickStartData;
struct FMoverSyncState;
struct FMoverAuxStateContext;

/** Parameters used when a modifier logic object is registered with, or unregistered from, a simulation. */
struct FInstancedMovementModifierRegistrationParams
{
	const FMoverSimContext& SimContext;
};

/** Why a modifier instance was activated. */
UENUM(BlueprintType)
enum class EMovementModifierActivationReason : uint8
{
	/** It was queued and started during a simulation tick. */
	Started,
	/**
	 * It is present in state applied from outside the simulation tick (a rollback to the authority's state, or a replicated update on
	 * an interpolated proxy) but wasn't active before. It may have started earlier, and whatever its activation did to movement and to
	 * its data is already in that state, so don't do it again (e.g. by queueing an instant movement effect or resetting its data).
	 */
	StateApplied,
};

/**
 * Parameters used when a modifier instance becomes active. The state is read-only: activation runs before this substep's
 * movement, which generates from the starting state, so writes here wouldn't affect it. To change position, orientation or
 * velocity before movement, queue an instant movement effect, unless Reason is StateApplied.
 */
struct FInstancedMovementModifierActivatedParams
{
	const FMoverSimContext& SimContext;
	const FMoverTimeStep& TimeStep;
	const FMoverTickStartData& StartingState;
	const FMoverSyncState& SyncState;
	const FMoverAuxStateContext& AuxState;
	EMovementModifierActivationReason Reason = EMovementModifierActivationReason::Started;
};

/** Why a modifier instance was deactivated. */
UENUM(BlueprintType)
enum class EMovementModifierDeactivationReason : uint8
{
	/** Its IsFinished returned true during a simulation tick. */
	Finished,
	/** It was cancelled, by handle or by tag, during a simulation tick. */
	Cancelled,
	/**
	 * It is absent from state applied from outside the simulation tick: a rollback to the authority's state, or a replicated update
	 * on an interpolated proxy. Whatever its deactivation did to movement is already in that state, so don't do it again (e.g. by
	 * queueing an instant movement effect).
	 */
	StateApplied,
};

/**
 * Parameters used when a modifier instance is deactivated. Like activation, this runs before the substep's movement: to change
 * position, orientation or velocity before it, queue an instant movement effect, unless Reason is StateApplied.
 */
struct FInstancedMovementModifierDeactivatedParams
{
	const FMoverSimContext& SimContext;
	const FMoverTimeStep& TimeStep;
	const FMoverTickStartData& StartingState;
	const FMoverSyncState& SyncState;
	const FMoverAuxStateContext& AuxState;
	EMovementModifierDeactivationReason Reason = EMovementModifierDeactivationReason::Finished;
};

/**
 * Parameters used before movement is generated and executed. The state is read-only, for the same reason as
 * FInstancedMovementModifierActivatedParams: queue an instant movement effect to change position, orientation or velocity.
 */
struct FInstancedMovementModifierPreMovementParams
{
	const FMoverSimContext& SimContext;
	const FMoverTimeStep& TimeStep;
	const FMoverTickStartData& StartingState;
	const FMoverSyncState& SyncState;
	const FMoverAuxStateContext& AuxState;
};

/**
 * Parameters used when a modifier whose logic implements IMoveProposer proposes a move. Like the movement mode's move, it is generated
 * from the substep's starting state, which already reflects this substep's set of active modifiers.
 */
struct FInstancedMovementModifierGenerateMoveParams
{
	const FMoverSimContext& SimContext;
	const FMoverTimeStep& TimeStep;
	const FMoverTickStartData& StartingState;
};

/** Parameters used after movement has been executed. */
struct FInstancedMovementModifierPostMovementParams
{
	const FMoverSimContext& SimContext;
	const FMoverTimeStep& TimeStep;
	const FMoverTickStartData& StartingState;
	FMoverSyncState& OutSyncState;
	FMoverAuxStateContext& OutAuxState;
};

/** The UMovementModifierLogic callbacks that can be dispatched to their Blueprint events. */
enum class EMovementModifierScriptEvents : uint8
{
	None = 0,
	OnActivated = 1 << 0,
	OnDeactivated = 1 << 1,
	OnPreMovement = 1 << 2,
	OnPostMovement = 1 << 3,
	IsFinished = 1 << 4,
	GenerateMove = 1 << 5,
	All = OnActivated | OnDeactivated | OnPreMovement | OnPostMovement | IsFinished | GenerateMove
};
ENUM_CLASS_FLAGS(EMovementModifierScriptEvents);

/** Base per-activation state for an instanced movement modifier. */
USTRUCT(BlueprintType)
struct FMovementModifierInstancedData
{
	GENERATED_BODY()

	UE_API FMovementModifierInstancedData();
	virtual ~FMovementModifierInstancedData() = default;

	virtual FMovementModifierInstancedData* Clone() const { return new FMovementModifierInstancedData(*this); }
	UE_API virtual UScriptStruct* GetScriptStruct() const;
	UE_API virtual bool operator==(const FMovementModifierInstancedData& Other) const;
	bool operator!=(const FMovementModifierInstancedData& Other) const { return !(*this == Other); }
	UE_API virtual void NetSerialize(FArchive& Ar);
	virtual void AddReferencedObjects(FReferenceCollector& Collector) const {}

	/**
	 * Allocates a default-initialized instance of the reflected data type, for callers that only know the
	 * UScriptStruct - a queue request that supplied no data, or a NetSerialize load changing type.
	 * @return null if DataType is not a usable FMovementModifierInstancedData subtype.
	 */
	static UE_API TSharedPtr<FMovementModifierInstancedData> MakeDefaultInstance(const UScriptStruct* DataType);

	/**
	 * The simulation time the activation started at, in milliseconds, stamped by the simulation; negative until then. Logic can derive
	 * the elapsed time from it and the time step. Ignored when queueing and kept when the data is written, so it can't be set.
	 */
	UPROPERTY(BlueprintReadOnly, Category = Mover)
	double StartSimTimeMs = -UE_BIG_NUMBER;

	/** How long the activation lasts, in milliseconds. Negative means it lasts until cancelled. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	double DurationMs = -1.0;
};

template<>
struct TStructOpsTypeTraits<FMovementModifierInstancedData> : public TStructOpsTypeTraitsBase2<FMovementModifierInstancedData>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * Stateless logic shared by all activations of one modifier type. Per-activation state lives in the instance
 * data, which the activation callbacks reach through AccessExecutionData.
 *
 * Logic objects are created on the game thread and registered with a simulation, which binds activations to
 * them by class. See UMoverSimulation::RegisterModifierLogicObject.
 *
 * Networking limitation: activations of the same logic and data type started in the same substep can't be told apart in
 * replicated state. If some of them can end while others continue, handles and activation callbacks may be attributed to the
 * wrong one on remote machines and in corrections (a warning is logged). Avoid starting such activations in the same substep, or
 * give them distinct data types. See FMovementModifierInstanceGroup::ApplyActivationChanges.
 *
 * Blueprint: this class is NotBlueprintable. A native subclass opts in to Blueprint extension with UCLASS(Blueprintable), and logic
 * written entirely in Blueprint derives from UBlueprintMovementModifierLogic. A Blueprint overrides the K2_ events. A callback is
 * dispatched to its event only when the Blueprint implements that event, so native logic keeps plain virtual calls. An event's parent
 * call runs the native callback with the original parameters. Logic with any Blueprint-implemented event reports that it can't run
 * off the game thread (see CanRunAsync), and simulations that always tick off it (ChaosMover) refuse it. A standalone Mover
 * whose simulation tick is allowed on worker threads (bUseAsyncMovementSimulationTick) doesn't check: like its movement modes and
 * transitions, its modifier logic must then be thread safe.
 *
 * Callbacks may change the activation's data, but a callback can run more than once for the same simulation time: a substep whose
 * time is fully refunded (e.g. by a mode transition) is re-run without restoring the data. Write values derived from the callback's
 * inputs rather than accumulating onto the previous data, e.g. compute elapsed time from the time step and StartSimTimeMs instead of
 * summing delta times.
 */
UCLASS(MinimalAPI, Abstract, NotBlueprintable)
class UMovementModifierLogic : public UObject
{
	GENERATED_BODY()

public:
	UE_API UMovementModifierLogic();

	UScriptStruct* GetInstancedDataType() const { return InstancedDataStructType; }

	/**
	 * Returns true if data of DataType can be read through this logic's instanced data type: the same type or a subtype.
	 * Activation callbacks static_cast the data to that type, so binding incompatible data would read past it.
	 */
	bool IsCompatibleDataType(const UScriptStruct* DataType) const
	{
		return InstancedDataStructType && DataType && DataType->IsChildOf(InstancedDataStructType);
	}

	/**
	 * Called on the simulation thread when a staged registration or unregistration takes effect, at the start of the
	 * simulation's next tick. No activation is in scope, so these must not call AccessExecutionData.
	 */
	virtual void OnRegistered(const FInstancedMovementModifierRegistrationParams& Params) {}
	virtual void OnUnregistered(const FInstancedMovementModifierRegistrationParams& Params) {}

	virtual void OnActivated(const FInstancedMovementModifierActivatedParams& Params) {}
	virtual void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) {}
	virtual void OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params) {}
	virtual void OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) {}
	UE_API virtual bool IsFinished(const FMoverTimeStep& TimeStep) const;

	/**
	 * Returns true if this logic's callbacks are safe to run off the game thread, e.g. on ChaosMover's physics thread: they must not
	 * touch actors, components or other game-thread-only objects. Simulations that tick off the game thread don't run logic that
	 * returns false.
	 */
	virtual bool SupportsAsync() const { return false; }

	/**
	 * Returns true if this logic may run off the game thread: it SupportsAsync and no callback is dispatched to a Blueprint event.
	 * Simulations that tick off the game thread check this rather than SupportsAsync.
	 */
	bool CanRunAsync() const { return ScriptDispatchedEvents == EMovementModifierScriptEvents::None && SupportsAsync(); }

	UE_API virtual void PostInitProperties() override;

	/** Returns the world of the object that owns this logic (e.g. the Mover component that registered it). */
	UE_API virtual UWorld* GetWorld() const override;

	/**
	 * Adds the gameplay tags carried by the activation described by InstanceData to InOutTags. This is the tag set a
	 * sync state's collected tags (UE::Mover::CollectGameplayTagsFromSyncState) report for the activation.
	 *
	 * Unlike the activation callbacks, the tag functions do NOT run inside the scoped execution context and must not call
	 * AccessExecutionData(): they are answered for a specific activation passed in directly, and are callable from the
	 * game thread against a sync state while the simulation is mid-tick. Implementations must therefore be a pure
	 * function of InstanceData and this object's configuration, so the same question always gets the same answer.
	 */
	virtual void GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const {}

	/**
	 * Reports whether the activation described by InstanceData carries the given tag. The default answers from
	 * GetGameplayTags; override only to answer more cheaply, and keep the two consistent. Same rules as GetGameplayTags.
	 */
	UE_API virtual bool HasGameplayTag(const FMovementModifierInstancedData& InstanceData, FGameplayTag TagToFind, bool bExactMatch) const;

protected:
	void SetInstancedDataType(UScriptStruct* InDataType) { InstancedDataStructType = InDataType; }

	/** The data of the activation in scope, as DataType or a type it derives from, so base logic classes can reach their own fields. */
	template <typename DataType = FMovementModifierInstancedData>
	DataType& AccessExecutionData() const
	{
		check(CurrentInstancedData.IsValid());
		check(CurrentInstancedData->GetScriptStruct()->IsChildOf(DataType::StaticStruct()));
		return static_cast<DataType&>(*CurrentInstancedData);
	}

	/** The data of the activation in scope, whatever its type, or null outside an activation callback. */
	FMovementModifierInstancedData* TryAccessExecutionData() const { return CurrentInstancedData.Get(); }

	// Blueprint events. Instead of copies of the substep's state, they receive a step handle, valid only during the event, through which
	// UMoverSimulationExtensionLibrary's nodes (Get StepHandle Input Data, Get / Set StepHandle Sync State Data, ...) copy just the structs a
	// Blueprint asks for. The handle reaches the state the native callback receives, with the same access: read-only, except in On Post
	// Movement. Native callbacks keep their parameter structs.

	/**
	 * Called when an activation starts, before this substep's movement. When Reason is State Applied, the activation is present in
	 * state applied from outside the simulation tick, which already includes whatever its activation did: skip side effects such as
	 * queueing instant movement effects or initializing its data. The parent call always receives the dispatch's own reason.
	 * @param StepHandle	Pass to Get StepHandle Input Data, Get StepHandle Sync State Data and Get StepHandle Aux State Data to read
	 *						this substep's input and starting state. Read-only here: only On Post Movement can set state. Valid only
	 *						during this event.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = Mover, DisplayName = "On Activated")
	UE_API void K2_OnActivated(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierActivationReason Reason);

	/**
	 * Called when an activation ends. When Reason is State Applied, the activation is absent from state applied from outside the
	 * simulation tick, which already includes whatever its deactivation did: skip side effects such as queueing instant movement
	 * effects. The parent call always receives the dispatch's own reason.
	 * @param StepHandle	Pass to Get StepHandle Input Data, Get StepHandle Sync State Data and Get StepHandle Aux State Data to read
	 *						this substep's input and starting state. Read-only here: only On Post Movement can set state. Valid only
	 *						during this event.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = Mover, DisplayName = "On Deactivated")
	UE_API void K2_OnDeactivated(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierDeactivationReason Reason);

	/**
	 * Called each substep before movement is generated.
	 * @param StepHandle	Pass to Get StepHandle Input Data, Get StepHandle Sync State Data and Get StepHandle Aux State Data to read
	 *						this substep's input and starting state. Read-only here: only On Post Movement can set state. Valid only
	 *						during this event.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = Mover, DisplayName = "On Pre Movement")
	UE_API void K2_OnPreMovement(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle);

	/**
	 * Called each substep after movement. The step handle's sync and aux state are the state movement produced, and this is the only
	 * event that can change them, with Set StepHandle Sync State Data and Set StepHandle Aux State Data. Those replace single structs
	 * in the state's collections, so the modifier group calling this event is never touched.
	 * @param StepHandle	Pass to Get StepHandle Input Data, Get StepHandle Sync State Data and Get StepHandle Aux State Data to read
	 *						the input and the state movement produced, and to Set StepHandle Sync State Data and Set StepHandle Aux
	 *						State Data to change that state. Valid only during this event.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = Mover, DisplayName = "On Post Movement")
	UE_API void K2_OnPostMovement(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle);

	/** Returns true when the activation should end. By default, an activation ends once its DurationMs has elapsed. */
	UFUNCTION(BlueprintNativeEvent, Category = Mover, DisplayName = "Is Finished")
	UE_API bool K2_IsFinished(const FMoverTimeStep& TimeStep) const;

	/**
	 * Proposes this activation's move for the substep, generated from the starting state. Set OutProposedMove's Mix Mode to choose how
	 * it combines with the other moves. Its Preferred Mode is only honored on the activation's first substep. Return false to propose
	 * nothing. Only called for logic that implements IMoveProposer. The step handle reads the substep's starting state. May call Set
	 * Active Modifier Data, but must not accumulate onto the data: see Set Active Modifier Data.
	 * @param StepHandle	Pass to Get StepHandle Input Data, Get StepHandle Sync State Data and Get StepHandle Aux State Data to read
	 *						this substep's input and starting state. Read-only here: only On Post Movement can set state. Valid only
	 *						during this event.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = Mover, DisplayName = "Generate Move")
	UE_API bool K2_GenerateMove(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, UPARAM(ref) FProposedMove& OutProposedMove) const;

	// The parent implementations run the native callbacks with the parameters of the dispatch in progress.
	UE_API virtual void K2_OnActivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierActivationReason Reason);
	UE_API virtual void K2_OnDeactivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierDeactivationReason Reason);
	UE_API virtual void K2_OnPreMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle);
	UE_API virtual void K2_OnPostMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle);
	UE_API virtual bool K2_IsFinished_Implementation(const FMoverTimeStep& TimeStep) const;
	UE_API virtual bool K2_GenerateMove_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, FProposedMove& OutProposedMove) const;

	/**
	 * Copies the data of the activation being called back into OutData. Only valid inside this logic's events. The output must be
	 * the activation's data type or one of its parent types. Const, so the const events (Generate Move, Is Finished) can call it.
	 * @return false if no activation is in scope or the output type doesn't match.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = Mover, DisplayName = "Get Active Modifier Data", meta = (BlueprintProtected, CustomStructureParam = "OutData"))
	UE_API bool K2_GetActiveModifierData(int32& OutData) const;
	DECLARE_FUNCTION(execK2_GetActiveModifierData);

	/**
	 * Overwrites the data of the activation being called back with InData. Only valid inside this logic's events. The input must be the
	 * activation's data type or one of its parent types. The activation's start time is kept, since the simulation owns it.
	 *
	 * Const so every event can call it, including Generate Move and Is Finished. Events can run more than once for the same simulation
	 * time (a substep whose time is fully refunded, e.g. by a mode transition, is re-run without restoring the data), so write values
	 * derived from the event's inputs rather than accumulating onto the previous data: no summing delta times, counting calls or
	 * adding offsets. Derive elapsed time from the time step and the activation's StartSimTimeMs instead.
	 * BlueprintPure = false because const callables otherwise default to pure, and a pure setter only runs when its return value is
	 * read, once per read.
	 * @return false if no activation is in scope or the input type doesn't match.
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure = false, CustomThunk, Category = Mover, DisplayName = "Set Active Modifier Data", meta = (BlueprintProtected, CustomStructureParam = "InData"))
	UE_API bool K2_SetActiveModifierData(const int32& InData) const;
	DECLARE_FUNCTION(execK2_SetActiveModifierData);

	/** Native counterpart of Get Active Modifier Data, for callers that only know the output's reflected type. */
	UE_API bool ReadActiveModifierData(const UScriptStruct* DataType, void* OutData) const;

	/** Native counterpart of Set Active Modifier Data, for callers that only know the input's reflected type. */
	UE_API bool WriteActiveModifierData(const UScriptStruct* DataType, const void* InData) const;

	UPROPERTY(EditDefaultsOnly, NoClear, Category = Mover, meta = (MetaStruct = "/Script/Mover.MovementModifierInstancedData"))
	TObjectPtr<UScriptStruct> InstancedDataStructType;

	/**
	 * The callbacks dispatched to their Blueprint events instead of straight to the native virtuals. PostInitProperties adds every
	 * event a Blueprint class implements. A native subclass may also set flags in its constructor, to route a natively implemented
	 * event through the same ProcessEvent path a Blueprint takes (used to test that path without a Blueprint compiler).
	 */
	EMovementModifierScriptEvents ScriptDispatchedEvents = EMovementModifierScriptEvents::None;

private:
	friend class FScopedMovementModifierLogicContext;
	friend struct FMovementModifierInstance;

	// Called by FMovementModifierInstance inside the activation's execution scope. Each calls the Blueprint event if it is dispatched
	// there, otherwise the native virtual.
	void DispatchOnActivated(const FInstancedMovementModifierActivatedParams& Params);
	void DispatchOnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params);
	void DispatchOnPreMovement(const FInstancedMovementModifierPreMovementParams& Params);
	void DispatchOnPostMovement(const FInstancedMovementModifierPostMovementParams& Params);
	bool DispatchIsFinished(const FMoverTimeStep& TimeStep) const;
	bool DispatchGenerateMove(const IMoveProposer& MoveProposer, const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const;

	/** Returns true if data of DataType can be read from or written to the activation in scope. Sets OutError otherwise. */
	bool CanAccessActiveModifierDataAs(const UScriptStruct* DataType, FText& OutError) const;

	TSharedPtr<FMovementModifierInstancedData> CurrentInstancedData;

	// The parameters of the Blueprint dispatch in progress, for the events' parent implementations. Only set on the game thread, since
	// logic with dispatched events never runs elsewhere.
	const FInstancedMovementModifierActivatedParams* DispatchingActivatedParams = nullptr;
	const FInstancedMovementModifierDeactivatedParams* DispatchingDeactivatedParams = nullptr;
	const FInstancedMovementModifierPreMovementParams* DispatchingPreMovementParams = nullptr;
	const FInstancedMovementModifierPostMovementParams* DispatchingPostMovementParams = nullptr;
	mutable const FInstancedMovementModifierGenerateMoveParams* DispatchingGenerateMoveParams = nullptr;
};

/**
 * Represents one activation instance of a movement modifier: shared logic plus independently owned instance data.
 *
 * An instance can be known by its logic class before its logic object is bound. Activations are queued by class and
 * bound to the simulation's registered logic on the simulation thread, and a replicated activation arrives carrying
 * only its class. ResolveMissingLogicObjects binds both.
 */
USTRUCT()
struct FMovementModifierInstance
{
	GENERATED_BODY()

	UE_API FMovementModifierInstance();
	UE_API FMovementModifierInstance(const TSharedRef<FMovementModifierInstancedData>& InData, UMovementModifierLogic* InLogic);

	/** Creates an instance identified only by its logic class. The logic object is bound later, by ResolveMissingLogicObjects. */
	UE_API FMovementModifierInstance(const TSharedRef<FMovementModifierInstancedData>& InData, TSubclassOf<UMovementModifierLogic> InLogicClass);

	/** Returns true if a logic object is bound. An instance can know its logic class before then; see GetLogicClass. */
	bool HasLogicObject() const { return Logic != nullptr; }

	/** Returns the bound logic object, or null if none is bound yet. */
	UMovementModifierLogic* GetLogicObject() const { return Logic.Get(); }

	/** The class of the bound logic, or the class this instance will be bound to if no logic is bound yet. */
	const UClass* GetLogicClass() const { return Logic ? Logic->GetClass() : LogicClass.Get(); }

	/** Returns true if logic is bound and the data is of the type it expects. */
	UE_API bool HasValidLogicAndData() const;

	/** Answers the tag query against this activation's data. False when no logic is bound. */
	UE_API bool HasGameplayTag(FGameplayTag TagToFind, bool bExactMatch) const;

	/** Adds the tags this activation's logic reports for its data to InOutTags. Adds nothing when no logic is bound. */
	UE_API void GetGameplayTags(FGameplayTagContainer& InOutTags) const;

	/**
	 * Binds the logic object of an instance that has none, using its logic class. Only logic whose data type is
	 * compatible with this instance's data is bound, since the logic reads the data through that type.
	 * @return true if the instance has logic afterwards, whether it already did or was just bound.
	 */
	UE_API bool ResolveMissingLogicObjects(const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic);

	const FMovementModifierInstancedData* GetData() const { return Data.Get(); }
	FMovementModifierInstancedData* GetMutableData() const { return Data.Get(); }

	UE_API void OnActivated(const FInstancedMovementModifierActivatedParams& Params) const;
	UE_API void OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) const;
	UE_API void OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params) const;
	UE_API void OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) const;
	UE_API bool IsFinished(const FMoverTimeStep& TimeStep) const;

	/**
	 * Has the logic propose this activation's move, if the logic implements IMoveProposer.
	 * @param OutPriority The proposer's priority, for resolving conflicting overrides. Set only when a move is proposed.
	 * @return true if a move was proposed. False if the logic isn't a proposer, or proposes nothing this substep.
	 */
	UE_API bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove, uint8& OutPriority) const;

	UE_API FMovementModifierInstance Clone() const;

	/**
	 * Handle identifying this activation, assigned when the request was queued. It is carried through clones
	 * so it stays valid across the sync state copies made for prediction and rollback, and is deliberately
	 * neither replicated nor part of equality: it is local to this client or server instance, so comparing it
	 * against an authority copy would report a difference that is not a real state divergence.
	 */
	const FMoverInstanceHandle& GetHandle() const { return Handle; }
	void SetHandle(const FMoverInstanceHandle& InHandle) { Handle = InHandle; }

	/** Reports the logic object, logic class and instance data to GC, so logic stays alive while any GC-visible state uses it. */
	UE_API void AddReferencedObjects(FReferenceCollector& Collector);

	/** Compares logic class and data. The logic object is not compared, so a replicated instance awaiting binding still matches. */
	UE_API bool operator==(const FMovementModifierInstance& Other) const;
	bool operator!=(const FMovementModifierInstance& Other) const { return !(*this == Other); }

	UE_API void NetSerialize(FArchive& Ar);

private:
	TSharedPtr<FMovementModifierInstancedData> Data;

	UPROPERTY(Transient)
	TObjectPtr<UMovementModifierLogic> Logic;

	/**
	 * Recorded whenever the class is known: from the bound logic, from a class-only queue request, or from NetSerialize.
	 * Lets the instance be identified and bound when it has no logic object.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UClass> LogicClass;

	UPROPERTY(Transient)
	FMoverInstanceHandle Handle;
};

template<>
struct TStructOpsTypeTraits<FMovementModifierInstance> : public TStructOpsTypeTraitsBase2<FMovementModifierInstance>
{
	enum
	{
		WithCopy = true
	};
};

/**
 * The set of instanced movement modifiers currently active on a simulation.
 *
 * This group deliberately holds no pending/queued list. Activation requests are intake, and intake must
 * not be rewound by a rollback: a request the player has already made still stands after a correction.
 * The simulation therefore owns the (non-replicated, lock-protected) queue and hands this group the
 * modifiers to start each substep. What belongs in rewindable state is the activation itself - an entry
 * in ActiveModifiers carrying the StartSimTimeMs stamped when it started - because that is what a replay
 * must reproduce.
 */
USTRUCT(BlueprintType)
struct FMovementModifierInstanceGroup
{
	GENERATED_BODY()

	UE_API FMovementModifierInstanceGroup();
	UE_API FMovementModifierInstanceGroup(const FMovementModifierInstanceGroup& Other);
	UE_API FMovementModifierInstanceGroup& operator=(const FMovementModifierInstanceGroup& Other);
	UE_API bool operator==(const FMovementModifierInstanceGroup& Other) const;
	bool operator!=(const FMovementModifierInstanceGroup& Other) const { return !(*this == Other); }

	/** Starts each modifier in ModifiersToActivate that has bound logic and compatible data, stamping its start time from TimeStep. */
	UE_API void ActivateModifiers(TArrayView<const TSharedPtr<FMovementModifierInstance>> ModifiersToActivate, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState);
	/**
	 * Removes finished modifiers, then calls OnDeactivated on each. A modifier is no longer in the group when its
	 * OnDeactivated runs, so SyncState (which normally holds this group) is consistent while callbacks inspect it.
	 */
	UE_API void DeactivateFinishedModifiers(const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState);

	/**
	 * Deactivates and removes every active modifier whose handle appears in HandlesToCancel.
	 *
	 * Cancellation goes through OnDeactivated directly rather than by forcing the finished check, because
	 * IsFinished is overridable: a logic class that decides completion on its own terms would otherwise ignore
	 * a cancel request entirely. As with DeactivateFinishedModifiers, modifiers are removed before their callbacks run.
	 *
	 * @return the number of modifiers that were cancelled.
	 */
	UE_API int32 CancelModifiers(TArrayView<const FMoverInstanceHandle> HandlesToCancel, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState);

	/**
	 * Deactivates and removes every active modifier that reports TagToCancel, the same way CancelModifiers does.
	 * @return the number of modifiers that were cancelled.
	 */
	UE_API int32 CancelModifiersWithTag(FGameplayTag TagToCancel, bool bExactMatch, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState);

	/** @return the active modifier carrying this handle, or null if no active modifier does. */
	UE_API const FMovementModifierInstance* FindActiveModifier(const FMoverInstanceHandle& Handle) const;

	/**
	 * @return the first active modifier whose logic is of LogicClass or a subclass of it, or null if there is none. Matched on the logic
	 * class, so a replicated activation whose logic object isn't bound yet is found too.
	 */
	UE_API const FMovementModifierInstance* FindActiveModifierByLogicClass(const UClass* LogicClass) const;

	/** @return true if any active modifier reports the given tag. */
	UE_API bool HasActiveModifierWithTag(FGameplayTag TagToFind, bool bExactMatch) const;

	/** Adds the gameplay tags of every active modifier in this group to InOutTags. */
	UE_API void GetActiveModifierTags(FGameplayTagContainer& InOutTags) const;

	/**
	 * For active modifiers that changed outside this simulation's tick: an interpolated sim proxy's replicated state, or the
	 * authority state a rollback restores. Binds logic to every activation in Current (and to those that ended), so tag queries on
	 * Current answer, then fires OnActivated / OnDeactivated on the activations that started and ended between Previous and Current.
	 * A continuing activation keeps its partner's logic, even if that logic has since been unregistered; the rest bind from
	 * RegisteredLogic.
	 *
	 * Limitation: activations of the same logic and data type started in the same substep share a key, so they can't be told apart.
	 * While they all continue, pairing them in order is correct. If some end while others continue, a survivor can take an ended
	 * activation's handle and OnDeactivated can run for the wrong one. A warning is logged when this happens (see
	 * HasIndistinguishableActivationCountChange).
	 *
	 * Handles aren't replicated, so activations are paired one-to-one, in order, by logic class, data type and start time; an
	 * activation replaced by another of the same kind therefore ends and starts. A paired activation in Current without a handle
	 * takes its partner's, so a handle stays valid across a correction.
	 *
	 * Movement callbacks (OnPreMovement / OnPostMovement) aren't fired. With bAsyncOnly, callbacks only fire for logic that
	 * SupportsAsync, for simulations that tick off the game thread.
	 */
	static UE_API void ApplyActivationChanges(const FMovementModifierInstanceGroup& Previous, const FMovementModifierInstanceGroup& Current, const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState, bool bAsyncOnly = false);

	/**
	 * True when some activations share a key (same logic class, data type and start time) and their number differs between
	 * Previous and Current, so ApplyActivationChanges can't tell which of them ended or started.
	 */
	static UE_API bool HasIndistinguishableActivationCountChange(const FMovementModifierInstanceGroup& Previous, const FMovementModifierInstanceGroup& Current);

	/**
	 * Removes active modifiers whose logic doesn't SupportsAsync, without deactivating them, and logs a warning for each. For
	 * simulations that tick off the game thread, which never activate such logic but can receive it bound in replicated state.
	 * Modifiers with no logic bound are kept.
	 */
	UE_API void RemoveModifiersWithoutAsyncSupport();

	/**
	 * Binds logic to active modifiers that have none, such as those received through replication. Modifiers whose logic
	 * can't be found among RegisteredLogic are removed, since they can't run.
	 */
	UE_API void ResolveMissingLogicObjects(const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic);

	/** Fires the matching callback on every active modifier, in activation order. */
	UE_API void OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params) const;
	UE_API void OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) const;

	UE_API void AddStructReferencedObjects(FReferenceCollector& Collector) const;
	UE_API void Reset();

	/** Compares which modifiers are present and their per-instance data, so an in-place data change counts as a change. */
	UE_API bool HasSameContents(const FMovementModifierInstanceGroup& Other) const;

	/** True when this group differs from the authority enough to warrant a correction: which modifiers are active, not their data. */
	UE_API bool ShouldReconcile(const FMovementModifierInstanceGroup& AuthorityGroup) const;

	UE_API void NetSerialize(FArchive& Ar, uint8 MaxNumModifiersToSerialize = MAX_uint8);

	UE_API FString ToSimpleString() const;

	const TArray<TSharedPtr<FMovementModifierInstance>>& GetActiveModifiers() const { return ActiveModifiers; }

private:
	/** Calls Func once for each shared activation key whose count differs between Previous and Current. */
	static void ForEachIndistinguishableActivationCountChange(const FMovementModifierInstanceGroup& Previous, const FMovementModifierInstanceGroup& Current,
		TFunctionRef<void(const FMovementModifierInstance& Key, int32 PreviousCount, int32 CurrentCount)> Func);

	/** Removes every active modifier ShouldCancel accepts, then calls OnDeactivated on each. Returns how many were removed. */
	int32 CancelMatchingModifiers(TFunctionRef<bool(const FMovementModifierInstance&)> ShouldCancel, const FInstancedMovementModifierDeactivatedParams& DeactivationParams);

	TArray<TSharedPtr<FMovementModifierInstance>> ActiveModifiers;
};

template<>
struct TStructOpsTypeTraits<FMovementModifierInstanceGroup> : public TStructOpsTypeTraitsBase2<FMovementModifierInstanceGroup>
{
	enum
	{
		WithCopy = true,
		WithIdenticalViaEquality = true,
		WithAddStructReferencedObjects = true
	};
};

#undef UE_API
