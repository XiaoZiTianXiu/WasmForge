// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EngineDefines.h"
#include "UAFModuleInstanceComponent.h"
#include "Module/TaskRunLocation.h"
#include "StructUtils/StructView.h"
#include "Subsystems/EngineSubsystem.h"
#include "Variables/UAFVariableOverridesDefs.h"
#include "SystemReference.generated.h"

#define UE_API UAF_API

struct FUAFSystemFactoryAsset;
class UUAFSystem;
struct FAnimNextParamType;
struct FAnimNextVariableReference;
struct FInstancedPropertyBag;
struct FUAFInputVariableReference;
struct FUAFOutputVariableReference;
struct FAnimNextModuleInstance;
enum class EAnimNextModuleInitMethod : uint8;
enum class EPropertyBagResult : uint8;
struct FAnimNextTraitEvent;
struct FTickFunction;
class UUAFComponent;
struct FUAFWeakSystemReference;
class UUAFRigVMAsset;
struct FMassUAFFragment;
class UMassUAFProcessor;
class UMassUAFInitializer;
class UMeshEntityComponentImpl_Skinned;
class UEntitySkeletonModifierStackImpl;
class UEntitySkeletonModifierSystemDestructor;
struct FEntitySkeletonModifierSystemFragment;
class UMassUAFDestructor;

namespace UE::UAF
{
enum class ESystemDependency : uint8;
struct FModuleTaskContext;
struct FInjectionRequest;
struct FModuleEventTickFunction;
struct FUAFInputVariableContext;
class FAnimNextModuleImpl;
class ISystemOutputAdapter;
class IClockProvider;
}

namespace UE::UAF::Tests
{
class FSystemReference_Creation;
class FSystem_WorldNotRetainedAfterTeardown;
struct FUAFComponentVariableAccessTests;
struct FUAFComponentOutputAccessTests;
struct FUAFChooserOutputParameterTests;
struct FUAFTransformNodeTests;
}

struct FUAFNotifyHandlerPipelineTests;
struct FUAFImmediateNotifyTests;
struct FUAFEventParametersTests;
struct FRigVMUserDefinedEventTraitTests;
struct FUAFAnimNodeEvalCQTests;
struct FUAFClockDeltaTimeTests;

namespace UE::UAF
{

// An owning reference to a UAF system.
// Provides a partially thread-safe API for interacting with UAF systems. Check individual methods for thread-safety. Methods that can only be called
// on the game thread will assert when called from non-game threads.
struct FSystemReference
{
	// Default-constructable only because it needs to be embedded in UObjects/UStructs
	FSystemReference() = default;

	// Move only, non-copyable
	FSystemReference(const FSystemReference&) = delete;
	FSystemReference& operator=(const FSystemReference&) = delete;
	UE_API FSystemReference(FSystemReference&&);
	UE_API FSystemReference& operator=(FSystemReference&&);

private:
	friend UUAFComponent;
	friend FUAFWeakSystemReference;
	friend UE::UAF::FModuleEventTickFunction;
	friend UE::UAF::FAnimNextModuleImpl;
	friend UE::UAF::Tests::FSystemReference_Creation;
	friend UE::UAF::Tests::FSystem_WorldNotRetainedAfterTeardown;
	friend UE::UAF::Tests::FUAFComponentVariableAccessTests;
	friend UE::UAF::Tests::FUAFComponentOutputAccessTests;
	friend UE::UAF::Tests::FUAFChooserOutputParameterTests;
	friend UE::UAF::Tests::FUAFTransformNodeTests;
	friend struct ::FUAFNotifyHandlerPipelineTests;
	friend struct ::FUAFImmediateNotifyTests;
	friend struct ::FUAFEventParametersTests;
	friend struct ::FRigVMUserDefinedEventTraitTests;
	friend struct ::FUAFAnimNodeEvalCQTests;
	friend struct ::FUAFClockDeltaTimeTests;
	friend UEntitySkeletonModifierStackImpl;
	friend UMeshEntityComponentImpl_Skinned;

	// @TODO: Temporarily friending Mass types, so that Mass can act as a system host similar to UAnimNextComponent.
	friend FMassUAFFragment;
	friend UMassUAFProcessor;
	friend UMassUAFInitializer;
	friend UMassUAFDestructor;

	// Construct an owning handle to a system instance.
	// Constructs a FAnimNextModuleInstance for use by worker threads.
	// Should be called only from the game thread.
	// InInputVariableContext must supply the host's root input variable context. The
	// host owns it (one level above the system) so externally-written Input values
	// survive system swaps and re-registration.
	UE_API FSystemReference(TConstStructView<FUAFSystemFactoryAsset> InAsset, UObject* InObject, EAnimNextModuleInitMethod InitMethod, TSharedPtr<UE::UAF::FUAFInputVariableContext> InInputVariableContext);

	// Starts up system pool
	static void Init();

	// Shuts down the system pool
	static void Destroy();

	// Reset this handle to invalid - gives up ownership
	// Should be called only from the game thread
	UE_API void Reset();

	// Check if this handle is valid
	// Can be called on any thread.
	UE_API bool IsValid() const;

	// Get the system that this handle references
	// Can be called on any thread.
	UE_API const UUAFSystem* GetSystem() const;

	// Bind this system's output component to the supplied adapter (e.g. a skeletal mesh), so it sources the
	// reference pose/LOD and drives the adapter's output. Used to run a system as a modifier-stack layer.
	// Should be called only from the game thread.
	UE_API void BindOutputToAdapter(UE::UAF::ISystemOutputAdapter& InAdapter) const;

	// Bind this system to the clock its host supplies, which its events then run on. The provider must outlive the system.
	// Should be called only from the game thread, before the system first runs.
	UE_API void BindClockToProvider(const UE::UAF::IClockProvider& InProvider) const;

	// Enables or disables the system
	// This operation is deferred until just before the next world tick (FWorldDelegates::OnWorldPreActorTick)
	// Can be called on any thread.
	UE_API void SetEnabled(bool bInEnabled) const;

#if UE_ENABLE_DEBUG_DRAWING
	// Enables or disables the system's debug drawing
	// This operation is deferred until just before the next world tick (FWorldDelegates::OnWorldPreActorTick)
	// Can be called on any thread.
	UE_API void ShowDebugDrawing(bool bInShowDebugDrawing) const;
#endif

	// Queue a task to run before the first user event
	// Can be called on any thread.
	// @param	InTaskFunction		The function to run
	void QueueTask(TUniqueFunction<void(const UE::UAF::FModuleTaskContext&)>&& InTaskFunction) const
	{
		QueueTask(FName(), MoveTemp(InTaskFunction), UE::UAF::ETaskRunLocation::Before);
	}
	
	// Queue a task to run at a particular point in a system's execution
	// Can be called on any thread.
	// @param	InSystemEventName	The name of the event in the system to run the supplied task relative to. If this is NAME_None, then the first user event will be used.
	// @param	InTaskFunction		The function to run
	// @param	InLocation			Where to run the task, before or after
	UE_API void QueueTask(FName InSystemEventName, TUniqueFunction<void(const UE::UAF::FModuleTaskContext&)>&& InTaskFunction, UE::UAF::ETaskRunLocation InLocation = UE::UAF::ETaskRunLocation::Before) const;

	// Queue an input trait event to be fired before the first user event
	// Can be called on any thread.
	// @param	InEvent				The event to queue
	UE_API void QueueInputTraitEvent(TSharedPtr<FAnimNextTraitEvent> Event) const;

	// Find the const tick function for the specified event. Useful to analyze/log prerequisites. Use AddDependency, RemoveDependency to actually modify dependencies
	// Should be called only from the game thread
	// @param	InEventName			The event associated to the wanted tick function
	UE_API const FTickFunction* FindTickFunction(FName InEventName) const;

	// Get the event name of the first user event
	// Should be called only from the game thread
	UE_API FName GetFirstUserEventName() const;

	// Get the event name of the last user event
	// Should be called only from the game thread
	UE_API FName GetLastUserEventName() const;

	// Run a specific Event in-place.
	// @TODO: Should only be called on unregistered tick functions.
	// @param	InEventName		The event we want to run.
	UE_API void RunEvent(FName InEventName, float DeltaTime) const;

	// Run any VM entry of the system by name in-place, e.g. a User Defined Event, which has no tick function for RunEvent to find.
	// Not thread safe: all of the system's events share one VM execute context, so this must never run alongside any of them
	// (including the system's own ticking), and the caller must keep the system alive for the call. The caller is responsible
	// for ordering against the system's own tick and for any locking; nothing here checks for it.
	// @param	InEventName		The entry to run
	// @param	InDeltaTime		The clock delta time for this event call, with actor time scaling applied
	// @return true if the event ran. False if the system is invalid, has not run its Initialize event yet, or has no entry named InEventName.
	UE_API bool RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime) const;

	// Same as above, for events that declare parameters (an Event Parameters trait on the User Defined Event node).
	// The call fills the event's parameter pins from InArguments, matching on name; a parameter missing from the bag keeps its default.
	// @param	InArguments		Values for the event's parameters. Not copied, so it only needs to live for the call
	UE_API bool RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime, const FInstancedPropertyBag& InArguments) const;

	// Add a dependency on a tick function to the specified event
	// Should be called only from the game thread
	// @param	InObject			The object that owns the tick function
	// @param	InTickFunction		The tick function to depend on
	// @param	InSystemEventName	The event to add the dependency to
	// @param	InDependency		The kind of dependency to add
	UE_API void AddDependency(UObject* InObject, FTickFunction& InTickFunction, FName InSystemEventName, UE::UAF::ESystemDependency InDependency) const;

	// Remove a dependency on a tick function from the specified event
	// Should be called only from the game thread
	// @param	InObject			The object that owns the tick function
	// @param	InTickFunction		The tick function that was depended on
	// @param	InSystemEventName	The event to remove the dependency from
	// @param	InDependency		The kind of dependency to remove
	UE_API void RemoveDependency(UObject* InObject, FTickFunction& InTickFunction, FName InSystemEventName, UE::UAF::ESystemDependency InDependency) const;

	// Add a dependency on a system event to the specified system event
	// Should be called only from the game thread
	// @param	InSystemEventName		The event to add the dependency to/from
	// @param	InOtherSystem			The reference to the other system whose dependencies are being modified
	// @param	InOtherSystemEventName	The other system's event to add the dependency to/from
	// @param	InDependency			The kind of dependency to add
	UE_API void AddSystemEventDependency(FName InSystemEventName, FUAFWeakSystemReference InOtherSystem, FName InOtherSystemEventName, UE::UAF::ESystemDependency InDependency) const;

	// Remove a dependency on a system event from the specified system event
	// Should be called only from the game thread
	// @param	InSystemEventName		The event to remove the dependency to/from
	// @param	InOtherSystem			The reference to the other system whose dependencies are being modified
	// @param	InOtherSystemEventName	The other system's event to remove the dependency to/from
	// @param	InDependency			The kind of dependency to remove
	UE_API void RemoveSystemEventDependency(FName InSystemEventName, FUAFWeakSystemReference InOtherSystem, FName InOtherSystemEventName, UE::UAF::ESystemDependency InDependency) const;

	// Set the value of the specified Input variable
	// Can be called on any thread.
	// @param	InVariable			The Input variable we want to set
	// @param	InType				The type of the variable we want to set
	// @param	InData				The data to set the variable with
	// @return see EPropertyBagResult
	UE_API EPropertyBagResult SetVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InData) const;

	// Accesses the Input variable of the specified name for writing.
	// Intended for copy-free, in-place writing of larger data structures & arrays; use ReadVariable to read.
	// Can be called on any thread.
	// @param	InVariable			The Input variable we want to access
	// @param	InType				The type of the variable we want to access
	// @param	InFunction			Function that will be called to allow modification of the variables
	// @return see EPropertyBagResult
	UE_API EPropertyBagResult WriteVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const;

	// Access an Input variable's value for read only.
	// This performs non-recursive locks on the system instance to ensure that concurrent access is respected, so care must be taken calling this from
	// animation worker tasks as deadlocks can occur.
	// Compatible value types convert on read.
	// Can be called on any thread.
	// @param	InVariable			The Input variable to get the value of
	// @param	InType				The type of the variable
	// @param	InFunction			Function that will be called if no errors occur
	// @return see EPropertyBagResult
	UE_API EPropertyBagResult ReadVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const;

	// Reads a completed-evaluation Output snapshot without accessing live animation storage.
	// Returns PropertyNotFound before the System's first completed evaluation, or if the System does not use the provider.
	// The callback must not retain the view.
	UE_API EPropertyBagResult ReadVariable(
		const FUAFOutputVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const;

	// Access an Internal- or Local-scope variable's value for read only, via the instance's live container storage.
	// Never reaches Input/Output variables; use the corresponding ReadVariable overload.
	// Debug and test tooling only.
	// Should be called only from the game thread, outside the system's update.
	UE_API EPropertyBagResult DebugReadInternalVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const;

	// Accesses an Internal- or Local-scope variable for writing, in place in the instance's live container storage.
	// Never reaches Input/Output variables. Use SetVariable/WriteVariable for Inputs; Outputs are animation-authored.
	// Debug and test tooling only.
	// Should be called only from the game thread, outside the system's update.
	UE_API EPropertyBagResult DebugWriteInternalVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const;

	// Access the supplied system component for reading.
	// Can be called on any thread.
	// @param	InFunction			Function that will be called to access the struct
	// @return true if the struct was available, otherwise false
	template<typename ComponentType>
	bool ReadComponent(TFunctionRef<void(TConstStructView<ComponentType> InComponentStruct)> InFunction) const
	{
		static_assert(std::is_base_of_v<FUAFModuleInstanceComponent, ComponentType>, "Component struct must be a child of FUAFModuleInstanceComponent");
		return ReadComponent(ComponentType::StaticStruct(), [&InFunction](FConstStructView InStructView)
			{
				InFunction(TConstStructView<ComponentType>(InStructView.Get<ComponentType>()));
			});
	}

	// Mesh and host transforms feed Get Mesh Transform, Get Host Transform and world-space conversions.
	// - Values are in world space. A system reads identity until a value is set.
	// - Callable from any thread. Each event applies only the latest value, before its graph runs.
	//   An event run from inside another event, such as a named notify, keeps that event's values.
	// - Inside an AutoRTFM transaction, the value is stored on commit and dropped on abort.
	// - Values survive a recompile. Calls on an invalid reference do nothing.
	// - Callers must not race a game-thread Reset of this reference.

	// Set the world transform of the mesh the system animates
	UE_API void SetMeshTransform(const FTransform& InMeshTransform) const;

	// Set the world transform of the system's host, such as the root component of a UUAFComponent's owner
	UE_API void SetHostTransform(const FTransform& InHostTransform) const;

#if WITH_EDITOR
public:
	// While suppressed, RunInitialTickInEditor records the system instead of ticking it; the recorded systems that are still alive
	// get their initial tick when the last suppression lifts. Calls nest. Advanced Copy suppresses for the whole copy: copied actors
	// are reinstanced while their systems still call into the source asset's classes.
	UE_API static void SuppressInitialTickInEditor(bool bInSuppress);

private:
	// Runs a linearized version of the initial tick of the system to support generating an output pose for editor worlds that dont tick
	// Should be called only from the game thread
	UE_API void RunInitialTickInEditor() const;
#endif

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Gets a variable's current value, whatever its declared scope Should be called only from the game thread, outside the system's update.
	UE_API EPropertyBagResult DebugGetVariableAnyScope(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutValue) const;
#endif

private:
	// Access the supplied system component for reading.
	UE_API bool ReadComponent(UScriptStruct* InComponentType, TFunctionRef<void(FConstStructView InComponentStruct)> InFunction) const;

	// Shared implementation of the public RunEventByName_ThreadUnsafe overloads. InArguments may be null for events without parameters.
	UE_API bool RunEventByName_Internal(FName InEventName, float InDeltaTime, const FInstancedPropertyBag* InArguments) const;

	// Internal only constructor for selective access to owned-ref APIs
	explicit FSystemReference(FAnimNextModuleInstance& InInstance);

	// Pointer to the instance
	TSharedPtr<FAnimNextModuleInstance> Ptr;
};

#if !UE_BUILD_SHIPPING
// Diagnostic. Verifies that no other live system still lists one of InInstance's tick functions as a tick prerequisite,
// at the point where InInstance is released.
//
// FTickFunction::Prerequisites holds a raw FTickFunction*, and the only validity check applied to it before it is
// dereferenced is a weak pointer to the *owning UObject* (see FTickFunction::QueueTickFunction). A system's tick
// functions live in FAnimNextModuleInstance::TickFunctions and die with the instance, but the UObject the instance is
// bound to routinely outlives it - so an edge that is not explicitly removed passes the weak-object check and
// dereferences freed memory on a later frame.
//
// RemoveAllExternalSubsequents() only unwinds edges recorded by FModuleEventTickFunction::AddSubsequent, which is
// reached solely via ESystemDependency::Subsequent. Edges added as ESystemDependency::Prerequisite record nothing on the
// prerequisite side, so nothing unwinds them if the prerequisite system is destroyed first. This reports that case at
// the point of the leak, with the destroying call stack intact, rather than crashing later in QueueTickFunction.
//
// O(live systems) per call, so gated behind UAF.ValidateInboundTickPrerequisites. Game thread only, and must not be
// called while the system pool lock is held.
UE_API void ValidateNoInboundTickPrerequisites(FAnimNextModuleInstance& InInstance);
#endif

}

// Engine subsystem used to manage system compilation routing, ticking and GC
UCLASS(MinimalAPI)
class UUAFEngineSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

private:
	UE_API UUAFEngineSubsystem();

	UE_API virtual void BeginDestroy() override;

#if WITH_EDITOR
	// Refresh any entries that use the provided asset as it has been recompiled.
	UE_API void OnCompileJobFinished(UUAFRigVMAsset* InAsset);
#endif

#if WITH_EDITOR
	// Handle used to hook asset compilation
	FDelegateHandle OnCompileJobFinishedHandle;

	// Handle used to hook the start of each engine frame.
	FDelegateHandle OnBeginFrameHandle;
#endif

	// Handle used to hook world tick
	FDelegateHandle OnWorldPreActorTickHandle;

	// Handle used to hook into GC
	FDelegateHandle OnPreGarbageCollectHandle;
};

#undef UE_API
