// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "MoverTypes.h"

#include "MoverSimulationExtensionLibrary.generated.h"

#define UE_API MOVER_API

struct FMoverPreStepContext;
struct FMoverPostStepContext;
struct FMoverInputCmdContext;
struct FMoverSyncState;
struct FMoverAuxStateContext;

// Which simulation extension hook, or movement modifier logic event, a step handle was issued for.
UENUM()
enum class EMoverSimulationStepHook : uint8
{
	None,
	PreStep,
	PostStep,
	// A Blueprint event of a movement modifier logic (UMovementModifierLogic).
	ModifierEvent,
};

/**
 * The state a movement modifier logic's Blueprint event reaches through its step handle: the same state the native callback
 * receives. The state is read-only, except in On Post Movement, where OutSyncState and OutAuxState are set to the state movement
 * produced, as the native callback's are mutable there.
 */
struct FMoverModifierStepContext
{
	const FMoverInputCmdContext& InputCmd;
	const FMoverSyncState& SyncState;
	const FMoverAuxStateContext& AuxState;
	FMoverSyncState* OutSyncState = nullptr;
	FMoverAuxStateContext* OutAuxState = nullptr;
};

/**
 * Identifies the simulation extension hook call that a Blueprint is running in.
 * The Blueprint extension functions receive a handle and pass it to the UMoverSimulationExtensionLibrary functions,
 * which use it to reach the live step state. The state is never copied into the Blueprint's parameters: a library call
 * only copies the one struct it asks for.
 * A handle is only valid during the hook call it was created for, and only on the thread running that call. A handle
 * that was kept, or that comes from another call, resolves to nothing, and every library function fails with it.
 */
USTRUCT(BlueprintType, MinimalAPI)
struct FMoverSimulationStepHandle
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 Serial = 0;

	UPROPERTY()
	EMoverSimulationStepHook Hook = EMoverSimulationStepHook::None;

	bool IsSet() const { return Serial != 0; }
};

// The hook call in progress on a thread, if any. Holds the handle for that call and a pointer to its context: Pre for
// an OnPreStep call, Post for an OnPostStep call, Modifier for a movement modifier logic's Blueprint event.
// Only FMoverSimulationStepScope writes it.
struct FMoverSimulationActiveStep
{
	FMoverSimulationStepHandle Handle;
	FMoverPreStepContext* Pre = nullptr;
	FMoverPostStepContext* Post = nullptr;
	const FMoverModifierStepContext* Modifier = nullptr;
};

/**
 * Makes a hook context available on the current thread during a Blueprint extension call, and creates the handle that
 * refers to it.
 * The dispatcher creates one scope around each call. UMoverSimulationExtensionLibrary checks handles against the scope
 * active on the calling thread.
 * The active scope is thread-local, so steps that run in parallel on different threads do not see each other's
 * contexts.
 */
struct FMoverSimulationStepScope
{
	UE_API explicit FMoverSimulationStepScope(FMoverPreStepContext& Context);
	UE_API explicit FMoverSimulationStepScope(FMoverPostStepContext& Context);
	UE_API explicit FMoverSimulationStepScope(const FMoverModifierStepContext& Context);
	UE_API ~FMoverSimulationStepScope();

	FMoverSimulationStepScope(const FMoverSimulationStepScope&) = delete;
	FMoverSimulationStepScope& operator=(const FMoverSimulationStepScope&) = delete;

	FMoverSimulationStepHandle GetHandle() const { return Handle; }

private:
	FMoverSimulationStepHandle Handle;
	// The step that was active on this thread before this scope. Restored when the scope ends.
	FMoverSimulationActiveStep Previous;
};

// The collections that a step handle gives access to. What the sync and aux state hold depends on the hook: the start
// state in OnPreStep, the final state in OnPostStep. See UMoverSimulationExtensionLibrary.
UENUM()
enum class EMoverSimulationStepData : uint8
{
	SyncState,
	AuxState,
	AdditionalOutputData,
	ExtensionData,
	InputCmd,
};

/**
 * Reads and writes the live state of the Mover simulation step that a Blueprint extension is running in, using the step
 * handle that the extension function received.
 * Every function is thread safe and only touches the one struct it is asked for. So a Blueprint extension only pays for
 * what it reads and writes.
 *
 * What the collections hold in each hook:
 * - OnPreStep: the sync and aux state are the state the step starts from. A write changes what the movement modes will
 *   read.
 * - OnPostStep: the sync and aux state are the step's final state. A write is stored in the frame, and first seen by
 *   the next step.
 * - In both hooks, the additional output data is this step's output for the game thread, and the extension data is
 *   read-only.
 * - The input is the step's input command, readable in OnPreStep only. It is read-only.
 *
 * Movement modifier logic's Blueprint events (UMovementModifierLogic) receive a handle too, to the state their native
 * callback gets:
 * - Every event except Is Finished can read the input and the sync and aux state. Generate Move reads the substep's
 *   starting state.
 * - Only On Post Movement can write, and only the sync and aux state, which there hold the state movement produced.
 *   Like an OnPostStep write, it is stored in the frame. The other events run before movement, which generates from
 *   the starting state, so a write there would have no effect; they queue an instant movement effect instead.
 * - There is no additional output data or extension data.
 *
 * Every write must be a deterministic function of what the step passed to the Blueprint, and must happen in the same
 * way on the server and on every client. After a correction, the step is replayed and compared against the server's
 * result. A write that depends on anything else, or that runs on only one side, makes every frame diverge.
 */
UCLASS(MinimalAPI)
class UMoverSimulationExtensionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Returns true if the handle refers to the hook call that this Blueprint is currently running in.
	UFUNCTION(BlueprintPure, Category = "Mover|Simulation", meta = (BlueprintThreadSafe))
	static UE_API bool IsStepHandleValid(FMoverSimulationStepHandle StepHandle);

	/** Name of the movement mode the step runs in: the mode it starts in during OnPreStep, its final mode in OnPostStep. None for an invalid handle. */
	UFUNCTION(BlueprintPure, Category = "Mover|Simulation", meta = (BlueprintThreadSafe))
	static UE_API FName GetMovementMode(FMoverSimulationStepHandle StepHandle);

	/**
	 * Copies the struct of the output pin's type out of the step's sync state.
	 * Fails if the handle is invalid, or if the sync state has no struct of exactly that type. A parent type does not
	 * match an entry of a derived type.
	 * @param TargetAsRawBytes	The struct to write to, a FMoverDataStructBase sub-type or a user-defined struct
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "TargetAsRawBytes", AllowAbstract = "false", DisplayName = "Get StepHandle Sync State Data"))
	static UE_API void K2_GetSyncStateData(FMoverSimulationStepHandle StepHandle, bool& DidSucceed, UPARAM(DisplayName = "Out Struct") int32& TargetAsRawBytes);

	/**
	 * Copies the struct into the step's sync state. Replaces the struct of exactly that type, or adds it if there is
	 * none.
	 * Fails if the handle is invalid, or if the sync state holds an entry of a different type that this struct would
	 * overwrite.
	 * The sync state is replicated and rolled back with the frame, so a struct added here needs NetSerialize,
	 * ShouldReconcile and Interpolate.
	 * @param SourceAsRawBytes	The struct to copy in, a FMoverDataStructBase sub-type or a user-defined struct
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "SourceAsRawBytes", AllowAbstract = "false", DisplayName = "Set StepHandle Sync State Data"))
	static UE_API bool K2_SetSyncStateData(FMoverSimulationStepHandle StepHandle, UPARAM(DisplayName = "Struct") const int32& SourceAsRawBytes);

	/**
	 * Same as Get StepHandle Sync State Data, but for the aux state. The aux state is rolled back with the frame, but
	 * never replicated.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "TargetAsRawBytes", AllowAbstract = "false", DisplayName = "Get StepHandle Aux State Data"))
	static UE_API void K2_GetAuxStateData(FMoverSimulationStepHandle StepHandle, bool& DidSucceed, UPARAM(DisplayName = "Out Struct") int32& TargetAsRawBytes);

	/**
	 * Same as Set StepHandle Sync State Data, but for the aux state. This is where an extension keeps its own per-step
	 * state. ChaosMover does not keep aux state between steps.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "SourceAsRawBytes", AllowAbstract = "false", DisplayName = "Set StepHandle Aux State Data"))
	static UE_API bool K2_SetAuxStateData(FMoverSimulationStepHandle StepHandle, UPARAM(DisplayName = "Struct") const int32& SourceAsRawBytes);

	/**
	 * Same as Get StepHandle Sync State Data, but for this step's AdditionalOutputData: the per-frame results sent to
	 * the game thread.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "TargetAsRawBytes", AllowAbstract = "false", DisplayName = "Get StepHandle Additional Output Data"))
	static UE_API void K2_GetAdditionalOutputData(FMoverSimulationStepHandle StepHandle, bool& DidSucceed, UPARAM(DisplayName = "Out Struct") int32& TargetAsRawBytes);

	/**
	 * Same as Set StepHandle Sync State Data, but for this step's AdditionalOutputData. ChaosMover interpolates this
	 * data between frames, so the struct needs Interpolate.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "SourceAsRawBytes", AllowAbstract = "false", DisplayName = "Set StepHandle Additional Output Data"))
	static UE_API bool K2_SetAdditionalOutputData(FMoverSimulationStepHandle StepHandle, UPARAM(DisplayName = "Struct") const int32& SourceAsRawBytes);

	/**
	 * Same as Get StepHandle Sync State Data, but for the step's input command, e.g. FCharacterDefaultInputs. Read-only.
	 * Fails in OnPostStep, which has no input.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "TargetAsRawBytes", AllowAbstract = "false", DisplayName = "Get StepHandle Input Data"))
	static UE_API void K2_GetInputCmdData(FMoverSimulationStepHandle StepHandle, bool& DidSucceed, UPARAM(DisplayName = "Out Struct") int32& TargetAsRawBytes);

	/** Copies the struct of the output pin's type out of the simulation's extension data (UMoverComponent::SetSimulationExtensionData). Read-only. */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Mover|Simulation", meta = (BlueprintThreadSafe, CustomStructureParam = "TargetAsRawBytes", AllowAbstract = "false", DisplayName = "Get StepHandle Extension Data"))
	static UE_API void K2_GetExtensionData(FMoverSimulationStepHandle StepHandle, bool& DidSucceed, UPARAM(DisplayName = "Out Struct") int32& TargetAsRawBytes);

	// Native functions behind the wildcard nodes, for tests and native callers.
	// They copy a struct of exactly DataType out of, or into, one of the step's collections. They return false when:
	// - the handle does not resolve,
	// - the collection cannot be read or written in this hook,
	// - (reads) the collection has no struct of that exact type,
	// - (writes) the collection holds an entry of a different type that this struct would overwrite.
	static UE_API bool CopyDataFromStep(FMoverSimulationStepHandle StepHandle, EMoverSimulationStepData SimulationStepData, const UScriptStruct* DataType, void* Target);
	static UE_API bool CopyDataToStep(FMoverSimulationStepHandle StepHandle, EMoverSimulationStepData SimulationStepData, const UScriptStruct* DataType, const void* Source);

private:
	DECLARE_FUNCTION(execK2_GetSyncStateData);
	DECLARE_FUNCTION(execK2_SetSyncStateData);
	DECLARE_FUNCTION(execK2_GetAuxStateData);
	DECLARE_FUNCTION(execK2_SetAuxStateData);
	DECLARE_FUNCTION(execK2_GetAdditionalOutputData);
	DECLARE_FUNCTION(execK2_SetAdditionalOutputData);
	DECLARE_FUNCTION(execK2_GetExtensionData);
	DECLARE_FUNCTION(execK2_GetInputCmdData);
};

#undef UE_API
