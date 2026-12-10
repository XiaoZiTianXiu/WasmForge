// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IClockProvider.h"
#include "ISystemOutputAdapter.h"
#include "Components/ActorComponent.h"
#include "Module/SystemReference.h"
#include "Param/ParamType.h"
#include "TraitCore/TraitEvent.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/ModuleTaskContext.h"
#include "Module/TaskRunLocation.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFOutputVariableReference.h"
#include "Variables/UAFVariableOverridesDefs.h"

#include "AnimNextComponent.generated.h"

struct FUAFSystemFactoryAsset;
struct FUAFBoneTransformLabelBinding;
struct FInstancedPropertyBag;

namespace UE::Workspace
{
	class IWorkspaceViewportController;
}

namespace UE::UAF::Debug
{
	struct FUAFVariableOverrides;
}

struct FAnimNextComponentInstanceData;
class UUAFSystem;
class USceneComponent;
class UAbstractSkeletonSetBinding;
class UAbstractSkeletonLabelBinding;
struct AnimNextVariableReference;
// TODO: if a public API is implemented, the forward declaration of this struct would no longer be needed.
struct FAnimMixerUtils;
struct FUAFWeakSystemReference;

namespace UE::UAF::UncookedOnly
{
	struct FUtils;
}

namespace UE::UAF::Editor
{
	class FAssetWizard;
	class FUAFViewportControllerBase;
	class SUAFGraphAssetPreview;
}

namespace UE::UAF::Tests
{
	struct FUAFSystemTests;
	struct FUAFComponentOutputAccessTests;
	struct FUAFComponentVariableAccessTests;
	struct FUAFTransformNodeTests;
}

// Description of a UAF component input
USTRUCT(meta=(Hidden))
struct FUAFComponentInputDesc
{
	GENERATED_BODY()

	// The component that this input uses for its input pose
	UPROPERTY(EditAnywhere, Category="Input", meta = (UseComponentPicker, AllowedClasses = "/Script/UAF.UAFComponent,/Script/Engine.SkeletalMeshComponent"))
	FComponentReference Component;

	// The input pose variable that this input maps to
	UPROPERTY(EditAnywhere, Category="Input", meta = (AllowedType = "FUAFValueBundle"))
	FUAFInputVariableReference Input;
};

// The operation to perform when outputting values with respect to a skeletal mesh component
UENUM()
enum class EUAFSkeletalMeshComponentOutputMode : uint8
{
	// Write the pose to the skeletal mesh component (i.e. animate it directly)
	WriteToSkeletalMeshComponentPose,

	// Do not write the pose to the skeletal mesh component. 
	// This can be useful to avoid unnecessary work if the skeletal mesh component's output is not rendered, or if this component is generating an 
	// intermediate output
	SkipWriteToSkeletalMeshComponentPose,
};

UCLASS(MinimalAPI, meta = (BlueprintSpawnableComponent))
class UUAFComponent : public UActorComponent, public UE::UAF::ISystemOutputAdapter, public UE::UAF::IClockProvider
{
	GENERATED_BODY()

	// UActorComponent interface
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Activate(bool bReset = false) override;
	virtual void Deactivate() override;
#if WITH_EDITOR
	virtual void PostApplyToComponent() override;
#endif

	// UObject interface
	virtual void Serialize(FArchive& Ar) override;
#if UAF_VARIABLE_OVERRIDES_ENABLED
	static void AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector);
#endif

	// ISystemOutputAdapter interface
	virtual FInputData GetInputData() const override;
	virtual void SignalOutputWritten(const UE::UAF::FModuleTaskContext& InContext) override;
	virtual void SignalOutputFinalized(const UE::UAF::FModuleTaskContext& InContext) override;

	// IClockProvider interface
	virtual float GetClockDeltaTime(float InTickDeltaTime) const override;
	
public:
	// Sets a system variable's value.
	// @param    Name     The name of the variable to set
	// @param    Value    The value to set the variable to
	UE_DEPRECATED(5.6, "This function is no longer used, please use SetVariableReference (for Blueprint) or SetVariable that takes a FAnimNextVariableReference")
	UFUNCTION(BlueprintCallable, Category = "UAF", DisplayName = "Set Variable", CustomThunk, meta = (CustomStructureParam = Value, UnsafeDuringActorConstruction, DeprecatedFunction, DeprecationMessage = "This function has been deprecated, please use Set Variable that takes a variable reference instead"))
	UAF_API void BlueprintSetVariable(FName Name, int32 Value);

	// Sets an Input variable's value.
	// @param    Variable The Input variable to set
	// @param    Value    The value to set the variable to
	UFUNCTION(BlueprintCallable, BlueprintInternalUseOnly, Category = "UAF", DisplayName = "Set Variable", CustomThunk, meta = (CustomStructureParam = Value, AutoCreateRefTerm = "Variable, Value", UnsafeDuringActorConstruction))
	UAF_API void BlueprintSetVariableReference(const FUAFInputVariableReference& Variable, const int32& Value);

	// Gets an Input variable's value.
	// @param    Variable The Input variable to get
	// @param    Value    The return value of the variable
	UFUNCTION(BlueprintCallable, BlueprintInternalUseOnly, Category = "UAF", DisplayName = "Get Input Variable", CustomThunk, meta = (CustomStructureParam = Value, AutoCreateRefTerm = "Variable, Value", UnsafeDuringActorConstruction))
	UAF_API void BlueprintGetVariableReference(const FUAFInputVariableReference& Variable, int32& Value);

	// Reads the last completed evaluation, never live worker-thread Output storage.
	// Returns false before the System's first completed evaluation, or if the System does not use the provider.
	UFUNCTION(BlueprintCallable, BlueprintInternalUseOnly, Category = "UAF", DisplayName = "Get Output Variable", CustomThunk, meta = (CustomStructureParam = Value, AutoCreateRefTerm = "Variable, Value", ReturnDisplayName = "Success", UnsafeDuringActorConstruction))
	UAF_API bool BlueprintGetOutputVariableReference(const FUAFOutputVariableReference& Variable, int32& Value);

	// Binds an actor component as the input source for an Input variable of FValueBundle type.
	// @param    Variable The Input variable to bind
	// @param    Component    The component to use as input source
	UFUNCTION(BlueprintCallable, BlueprintInternalUseOnly, Category = "UAF", DisplayName = "Set Input Binding", meta = (AutoCreateRefTerm = "Variable, Component", UnsafeDuringActorConstruction))
	UAF_API void BlueprintSetInputBinding(const FUAFInputVariableReference& Variable, UActorComponent* Component);
	
	// Set an Input variable.
	// @param    InVariable         The Input variable to set
	// @param    InValue            The value to set the variable to
	// @return true if the variable was set correctly
	template<typename ValueType>
	bool SetVariable(const FUAFInputVariableReference& InVariable, const ValueType& InValue)
	{
		return SetVariableInternal(InVariable, FAnimNextParamType::GetType<ValueType>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&InValue), sizeof(ValueType))) == EPropertyBagResult::Success;
	}

	// Get an Input variable.
	// @param    InVariable         The Input variable to get
	// @param    OutValue           The return value of the variable
	// @return true if the variable was gotten correctly
	template <typename ValueType>
	bool GetVariable(const FUAFInputVariableReference& InVariable, ValueType& OutValue)
	{
		return GetVariableInternal(InVariable, FAnimNextParamType::GetType<ValueType>(), TArrayView<uint8>(reinterpret_cast<uint8*>(&OutValue), sizeof(ValueType))) == EPropertyBagResult::Success;
	}

	// Get an Output variable from the last completed evaluation.
	// @param    InVariable         The Output variable to get
	// @param    OutValue           The return value of the variable
	// @return false before the System's first completed evaluation, or if the System does not use the provider.
	template<typename ValueType>
	bool GetOutputVariable(const FUAFOutputVariableReference& InVariable, ValueType& OutValue)
	{
		return ReadVariableInternal(InVariable, FAnimNextParamType::GetType<ValueType>(), [&OutValue](TConstArrayView<uint8> Memory)
		{
			check(Memory.Num() == sizeof(ValueType));
			OutValue = *reinterpret_cast<const ValueType*>(Memory.GetData());
		}) == EPropertyBagResult::Success;
	}

	// Accesses an Input variable for writing.
	// This is intended to allow for copy-free writing of larger data structures & arrays, rather than read access.
	// @param    InVariable         The Input variable to set
	// @param    InFunction         The function used to modify the variable, called back immediately on the game thread if the variable exists.
	// @return true if the variable was accessed successfully
	template<typename ValueType>
	bool WriteVariable(const FUAFInputVariableReference& InVariable, TFunctionRef<void(ValueType&)> InFunction)
	{
		return WriteVariableInternal(InVariable, FAnimNextParamType::GetType<ValueType>(), [&InFunction](TArrayView<uint8> InData)
		{
			InFunction(*reinterpret_cast<ValueType*>(InData.GetData()));
		}) == EPropertyBagResult::Success;
	}

	template<typename ValueType>
	UE_DEPRECATED(5.8, "External variable access reaches Input-scope variables only; use the FUAFInputVariableReference overload")
	bool SetVariable(const FAnimNextVariableReference& InVariable, const ValueType& InValue)
	{
		return SetVariable(FUAFInputVariableReference(InVariable), InValue);
	}

	template <typename ValueType>
	UE_DEPRECATED(5.8, "External variable access reaches Input-scope variables only; use the FUAFInputVariableReference overload")
	bool GetVariable(const FAnimNextVariableReference& InVariable, ValueType& OutValue)
	{
		return GetVariable(FUAFInputVariableReference(InVariable), OutValue);
	}

	template<typename ValueType>
	UE_DEPRECATED(5.8, "External variable access reaches Input-scope variables only; use the FUAFInputVariableReference overload")
	bool WriteVariable(const FAnimNextVariableReference& InVariable, TFunctionRef<void(ValueType&)> InFunction)
	{
		return WriteVariable(FUAFInputVariableReference(InVariable), InFunction);
	}

	// Read a bone-transform label's current world-space transform off the live system output pose. GT-safe. False if the system isn't live or the label can't resolve this frame.
	UAF_API bool GetBoneTransformWorld(const FUAFBoneTransformLabelBinding& InBinding, FTransform& OutWorldTransform) const;

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Returns the current value of a variable regardless of scope, for variable debugging features in editor
	// Debug tooling only. Game thread, outside the system's update.
	// @param    InVariable         The variable to read
	// @param    InType             The type to read as (compatible types convert)
	// @param    OutValue           Correctly sized buffer to receive the value
	// @return see EPropertyBagResult
	UAF_API EPropertyBagResult DebugGetVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutValue) const;
#endif

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Variable debug overrides: values registered here will overwrite variable values every update
	// Driven by the UAF.SetOverrideVariable console commands and by the editor's Variable Watch
	// Records an override, replacing any already held for the same variable.
	// @param    InPropertyPath     Variable name, optionally qualified as Asset.Variable
	// @param    InValue            The value as text, in the form the property editor exports
	// @param    OutError           Set when the call fails, for the caller to report
	// @return true if the override was recorded
	UAF_API bool SetVariableOverride(FStringView InPropertyPath, FStringView InValue, FString& OutError);

	// Drops the override for a variable, letting it evaluate normally again.
	// @return true if an override matched InPropertyPath
	UAF_API bool ClearVariableOverride(FStringView InPropertyPath);

	UAF_API void ClearVariableOverrides();

	UAF_API bool HasVariableOverrides() const;

	// Enumerates the current overrides as (variable, scope, value text)
	UAF_API void ForEachVariableOverride(TFunctionRef<void(const FAnimNextVariableReference&, EUAFVariableScope, const FString&)> InFunction) const;

	// Applies the overrides belonging to InPhase into the supplied instance.
	UAF_API void ApplyVariableOverrides(const FUAFAssetInstance& InInstance, UE::UAF::Debug::EVariableOverrideApplyPhase InPhase) const;

	// Applies the overrides belonging to InPhase into this component's own running system. For callers that hold only the component.
	UAF_API void ApplyVariableOverrides(UE::UAF::Debug::EVariableOverrideApplyPhase InPhase) const;

	// Applies every override, regardless of phase, into this component's own running system.
	UAF_API void ApplyVariableOverrides() const;
#endif

	// Enable or disable debug drawing. Note only works in builds with UE_ENABLE_DEBUG_DRAWING enabled
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void ShowDebugDrawing(bool bShowDebugDrawing);

	// Queue a task to run during execution 
	UAF_API void QueueTask(FName InModuleEventName, TUniqueFunction<void(const UE::UAF::FModuleTaskContext&)>&& InTaskFunction, UE::UAF::ETaskRunLocation InLocation = UE::UAF::ETaskRunLocation::Before);

	// Queues an input trait event
	// Input events will be processed in the next graph update after they are queued
	UAF_API void QueueInputTraitEvent(FAnimNextTraitEventPtr Event);

	// Get a reference to the registered system
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API FUAFWeakSystemReference GetSystemReference() const;

	// Find the tick function for the specified event
	// @param	InEventName			The event associated to the wanted tick function
	UAF_API const FTickFunction* FindTickFunction(FName InEventName) const;

	// Run any event of the system by name in place, including User Defined Events, which do not tick
	// Not thread safe: the caller must make sure the system's events are not running; see FSystemReference::RunEventByName_ThreadUnsafe
	// @param	InEventName			The event to run. Logs a warning if the system has no such event
	// @param	InDeltaTime			The clock delta time for this event call, with actor time scaling applied
	// @return true if the event ran
	UAF_API bool RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime);

	// Same as above, for events that declare parameters; see FSystemReference::RunEventByName_ThreadUnsafe
	// @param	InArguments			Values for the event's parameters, matched by name
	UAF_API bool RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime, const FInstancedPropertyBag& InArguments);

	// Add a prerequisite tick function dependency to the specified event
	// @param	InObject			The object that owns the tick function
	// @param	InTickFunction		The tick function to depend on
	// @param	InEventName			The event to add the dependency to
	UAF_API void AddPrerequisite(UObject* InObject, FTickFunction& InTickFunction, FName InEventName);

	// Add a prerequisite dependency on the component's primary tick function to the specified event
	// The component will tick before the event
	// @param	Component			The component to add as a prerequisite 
	// @param	EventName			The event to add the dependency to
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void AddComponentPrerequisite(UActorComponent* Component, FName EventName);

	// Add a subsequent tick function dependency to the specified event
	// @param	InObject			The object that owns the tick function
	// @param	InTickFunction		The tick function to depend on
	// @param	InEventName			The event to add the dependency to
	UAF_API void AddSubsequent(UObject* InObject, FTickFunction& InTickFunction, FName InEventName);

	// Add a subsequent dependency on the component's primary tick function to the specified event
	// The component will tick after the event
	// @param	Component			The component to add as a subsequent of the event
	// @param	EventName			The event to add the dependency to
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void AddComponentSubsequent(UActorComponent* Component, FName EventName);

	// Remove a prerequisite tick function dependency from the specified event
	// @param	InObject			The object that owns the tick function
	// @param	InTickFunction		The tick function that was depended on
	// @param	InEventName			The event to remove the dependency from
	UAF_API void RemovePrerequisite(UObject* InObject, FTickFunction& InTickFunction, FName InEventName);

	// Remove a prerequisite on the component's primary tick function from the specified event
	// @param	Component			The component to remove as a prerequisite 
	// @param	EventName			The event to add the dependency to
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void RemoveComponentPrerequisite(UActorComponent* Component, FName EventName);
	
	// Remove a prerequisite tick function dependency from the specified event
	// @param	InObject			The object that owns the tick function
	// @param	InTickFunction		The tick function that was depended on
	// @param	InEventName			The event to remove the dependency from
	UAF_API void RemoveSubsequent(UObject* InObject, FTickFunction& InTickFunction, FName InEventName);

	// Remove a subsequent dependency on the component's primary tick function from the specified event
	// @param	Component			The component to remove as a subsequent of the event
	// @param	EventName			The event to add the dependency to
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void RemoveComponentSubsequent(UActorComponent* Component, FName EventName);
	
	// Add a prerequisite anim next event dependency to the specified event
	// @param	InEventName			The event name in this component
	// @param	InTickFunction		The other component we want a prerequisite on
	// @param	InEventName			The other component's event name
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void AddModuleEventPrerequisite(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName);

	// Add a subsequent anim next event dependency to the specified event
	// @param	InEventName			The event name in this component
	// @param	InTickFunction		The other component we want to add a prerequisite to
	// @param	InEventName			The other component's event name
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void AddModuleEventSubsequent(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName);

	// Remove a prerequisite anim next event dependency from the specified event
	// @param	InEventName			The event name in this component
	// @param	InTickFunction		The other component we want to remove a prerequisite from
	// @param	InEventName			The other component's event name
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void RemoveModuleEventPrerequisite(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName);

	// Remove a subsequent anim next event dependency from the specified event
	// @param	InEventName			The event name in this component
	// @param	InTickFunction		The other component we want to remove a prerequisite to
	// @param	InEventName			The other component's event name
	UFUNCTION(BlueprintCallable, Category = "UAF")
	UAF_API void RemoveModuleEventSubsequent(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName);

	// Returns the abstract skeleton set binding this component will evaluate with.
	UAbstractSkeletonSetBinding* GetSetBinding() const { return SetBinding; }

	// Returns the abstract skeleton label binding this component will evaluate with.
	UAbstractSkeletonLabelBinding* GetLabelBinding() const { return LabelBinding; }

	TConstStructView<FUAFSystemFactoryAsset> GetAssetData() const { return AssetData; }

	// Returns the skeletal mesh component this component outputs to.
	// Resolves it on demand if called before registration has cached it (e.g. from components bound while the system is allocated).
	UAF_API USkeletalMeshComponent* GetOutputSkeletalMeshComponent() const;

	// can only be called when component is not registered
	UAF_API void SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>&& AssetData);

private:
	UAF_API void SetAssetFromObject(const UObject* InAsset);
	UAF_API void SetAssetInternal(TConstStructView<FUAFSystemFactoryAsset> AssetData);
	UAF_API void SetAssetInternal(TInstancedStruct<FUAFSystemFactoryAsset>&& AssetData);

	UAF_API void RegisterSystem();
	UAF_API void UnregisterSystem();

	UAF_API bool IsModuleValid();

	DECLARE_FUNCTION(execBlueprintSetVariable);
	DECLARE_FUNCTION(execBlueprintSetVariableReference);
	DECLARE_FUNCTION(execBlueprintGetVariableReference);
	DECLARE_FUNCTION(execBlueprintGetOutputVariableReference);

	// Qualifies a name-only reference from the deprecated Set Variable node against the
	// registered Input providers; fully-qualified references pass through unchanged
	UAF_API FUAFInputVariableReference ResolveNameOnlyVariable(const FUAFInputVariableReference& InVariable) const;

	// Sets the value of the specified variable
	UAF_API EPropertyBagResult SetVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue);

	// Gets the value of the specified variable, expects OutNewValue to be correctly sized
	UAF_API EPropertyBagResult GetVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutNewValue);
	
	// Accesses value of the specified variable for writing
	UAF_API EPropertyBagResult WriteVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction);

	// Accesses value of the specified variable for reading
	UAF_API EPropertyBagResult ReadVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction);
	UAF_API EPropertyBagResult ReadVariableInternal(const FUAFOutputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction);

	// Determine what skeletal mesh component to write to
	USkeletalMeshComponent* DetermineSkeletalMeshComponent() const;

	// Called on registration, sets up IO
	void SetupInputOutput();

	// Called on registration, or lazily on dependent registration, as component registration order is not guaranteed 
	void AllocateSystem();
	
	// If applicable, sets up a tick order dependency between this UAF System and the Character Movement Component
	// Only set up for characters and if this component targets the character mesh and bSetupCharacterMovementDependency is set
	void SetupCharacterMovementDependency();
	// Removes the tick dependency between the system this component runs and the character movement component, if it was previously set
	void ReleaseCharacterMovementDependency();

	// Mirrors the output mesh's and the owner's world transforms into the system
	void BindTransforms();
	// Removes only the handles this component added
	void UnbindTransforms();
	void PushTransforms() const;

private:
	friend struct UE::UAF::UncookedOnly::FUtils;
	friend struct FAssetBlueprintTests;
	friend class UE::UAF::Editor::FAssetWizard;
	// TODO ideally there would be a public API for the things FAnimMixerUtils does, so it wouldn't be necessary.
	friend struct FAnimMixerUtils;
	friend class UE::UAF::Editor::FUAFViewportControllerBase;
	friend class UE::UAF::Editor::SUAFGraphAssetPreview;
	friend UE::UAF::Tests::FUAFSystemTests;
	friend UE::UAF::Tests::FUAFComponentOutputAccessTests;
	friend UE::UAF::Tests::FUAFComponentVariableAccessTests;
	friend UE::UAF::Tests::FUAFTransformNodeTests;

	// The asset that this component will run
#if WITH_EDITORONLY_DATA
	UE_DEPRECATED(5.8, "UAnimNextComponent::Asset is replaced by AssetData")
	UPROPERTY()
	TObjectPtr<UObject> Asset_DEPRECATED = nullptr;
#endif // WITH_EDITORONLY_DATA

	UPROPERTY(EditAnywhere, Category="Animation", meta=(ExcludeBaseStruct))
	TInstancedStruct<FUAFSystemFactoryAsset> AssetData;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UUAFSystem> Module_DEPRECATED = nullptr;
#endif

	// The inputs to this UAF system. These map the outputs of other UAF components to the specified input values of this component's current system.
	// ~ Note that these are EditDefaultsOnly to work around limitations with array editing for component instances. If we want to make these
	// ~ per-instance-editable, then we may need a custom handler for component instance data to support that.
	UPROPERTY(EditDefaultsOnly, Category="Input")
	TArray<FUAFComponentInputDesc> Inputs;

	// The skeletal mesh component that this UAF system will animate against.
	// If this is not set, then the first component that is found on the actor will be used.
	// Note that setting this does not necessarily mean that the mesh's pose will be written by the UAF system, only that the output value will match
	// the skeletal mesh component's 'shape'.
	// ~ Note that this is EditDefaultsOnly to complement Inputs.
	UPROPERTY(EditDefaultsOnly, Category="Output", meta = (UseComponentPicker, AllowedClasses = "/Script/Engine.SkeletalMeshComponent"))
	FComponentReference OutputComponent;

	// The operation to perform when outputting values with respect to a skeletal mesh component
	UPROPERTY(EditDefaultsOnly, Category="Output")
	EUAFSkeletalMeshComponentOutputMode SkeletalMeshComponentOutputMode = EUAFSkeletalMeshComponentOutputMode::WriteToSkeletalMeshComponentPose;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> CachedSkeletalMeshComponent;

	// A component to read a transform from, and the TransformUpdated handle bound on it
	struct FTransformBinding
	{
		TWeakObjectPtr<USceneComponent> Source;
		FDelegateHandle Handle;
	};
	FTransformBinding MeshTransformSource;
	// Has no handle when the host is the mesh, because the mesh binding pushes both transforms
	FTransformBinding HostTransformSource;

	// Owning reference to the registered system
	UE::UAF::FSystemReference SystemReference;

	// Root input variable context for systems run by this component. Kept across system
	// swaps so externally-written Input values survive; destroyed with the component.
	TSharedPtr<UE::UAF::FUAFInputVariableContext> InputVariableContext;

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Debug variable overrides, created by the first SetVariableOverride and released by the
	// call that empties them. Null on every component nobody is debugging.
	TUniquePtr<UE::UAF::Debug::FUAFVariableOverrides> VariableOverrides;
#endif

	// Cached mapping between publicly exposed FValueBundle variables and their currently bound actor-components
	UPROPERTY(transient)
	TMap<FAnimNextVariableReference, TWeakObjectPtr<UActorComponent>> InputToComponentMappings;

	// Serial number, updated on worker threads when output is written
	uint32 WriteSerialNumber = 0;

	// How to initialize the system
	UPROPERTY(EditAnywhere, Category="Animation")
	EAnimNextModuleInitMethod InitMethod = EAnimNextModuleInitMethod::InitializeAndPauseInEditor;

	/** When checked, the system's debug drawing instructions are drawn in the viewport */
	UPROPERTY(EditAnywhere, Category = "Animation")
	uint8 bShowDebugDrawing : 1 = false;
	
	// When set, this component automatically adds a tick prerequisite to ensure the owning character's movement component ticks before this system.
	// Only takes effect if the owner is or inherits from ACharacter and this component outputs to its Mesh component.
	// This mimics the default behavior on a character when animation blueprints are used. */
	UPROPERTY(EditAnywhere, Category = "Animation")
	uint8 bSetupCharacterMovementDependency : 1 = true;
	uint8 bCharacterMovementDependencyHasBeenSet : 1 = false;

	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TObjectPtr<UAbstractSkeletonSetBinding> SetBinding;
	
	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
};
