// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextVariableReference.h"
#include "StructUtils/PropertyBag.h"
#include "Variables/UAFVariableScope.h"
#include "Variables/UAFVariableOverridesDefs.h"
#include "UAFInstanceVariableData.generated.h"

struct FRigVMExternalVariableDef;
class UUAFRigVMAsset;
class UUAFSharedVariables;
struct FUAFAssetInstance;
struct FAnimNextModuleInstance;
struct FAnimNextGraphInstance;
struct FAnimNextParamType;
struct FUAFInstanceVariableData;
struct FRigVMExternalVariableRuntimeData;
struct FAnimNextRigVMAssetStructData;
struct FUAFInstanceVariableContainer;
struct FUAFRigVMComponent;
class IRigVMRuntimeAssetInterface;

namespace UE::UAF::Tests { struct FUAFBindingTestFixture; struct FUAFNotifyHandlerTestFixture; }

namespace UE::UAF
{
template<typename TSharedData> struct TControlRigTraitBase;
struct FVariableOverrides;
	struct FVariableOverridesCollection;
	struct FUAFOutputVariableContext;
	struct FUAFOutputVariableProviderHandle;
	struct FUAFTrace;
	struct FInstanceTaskContext;
	struct FAssetParameterBindingsInstance;
}


USTRUCT()
struct FUAFInstanceVariableData
{
	GENERATED_BODY()

	FUAFInstanceVariableData() = default;

	// GC support
	void AddStructReferencedObjects(FReferenceCollector& Collector);

private:
	friend FUAFAssetInstance;
	friend FAnimNextModuleInstance;
	friend FAnimNextGraphInstance;
	friend UE::UAF::FUAFTrace;
	friend UE::UAF::FInstanceTaskContext;
	friend UE::UAF::FAssetParameterBindingsInstance;
	friend FUAFRigVMComponent;
	template<typename T> friend struct UE::UAF::TControlRigTraitBase;
	friend struct UE::UAF::Tests::FUAFBindingTestFixture;
	friend struct UE::UAF::Tests::FUAFNotifyHandlerTestFixture;

	// Initialize from a host's asset and its references
	// @param	bInstanceLocalOwnVariables	If true, the variables declared on the instance's own asset are allocated in a container
	//										owned by this instance rather than shared with ancestors or the module registry
	void Initialize(const FUAFAssetInstance& InHostInstance, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, bool bInstanceLocalOwnVariables = false);

	// Adds a container for InAsset's variables. Overrides take precedence; otherwise the container is shared with the
	// nearest ancestor holding one, then the module-wide registry.
	// @param	bInstanceLocal		If true (and no override applies), skip sharing and create a container owned by this instance alone
	void AddVariablesContainer(const UObject* InAsset, const FUAFAssetInstance& InInstance, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, bool bInstanceLocal = false);

	void RegisterOutputProviders(const FUAFAssetInstance& InInstance);

	// Reset to the default state
	void Reset();

#if WITH_EDITOR
	// Used during compilation, migrate all variables to new bags according to new defaults.
	void Migrate(const FUAFAssetInstance& InHostInstance);
#endif

	// Resolve any VariableOverrides to FUAFInstanceVariableContainer::ResolvedOverrides
	void ResolveOverrides();

	// Gets the value of the specified variable. If the type does not match exactly then a conversion will be attempted.
	UAF_API EPropertyBagResult GetVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutResult, const FProperty* InDestProperty = nullptr) const;

	// Access mutable Internal/Local/Output memory during UAF execution. Inputs are read-only.
	// Type must match strictly, no conversions are performed.
	UAF_API EPropertyBagResult AccessVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8>& OutResult) const;

	// Debug access to Internal/Local container memory only. Rejects both Input and Output.
	UAF_API EPropertyBagResult AccessInternalVariable(
		const FAnimNextVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TArrayView<uint8>& OutResult) const;

	// Sets the value of the specified variable. If the type does not match exactly then a conversion will be attempted.
	UAF_API EPropertyBagResult SetVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue) const;

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Overwrites a variable's current value whatever its declared scope. Debug tooling only (variable overrides).
	UAF_API EPropertyBagResult DebugSetVariableAnyScope(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue) const;

	// Enumerates every variable visible on this instance, paired with the asset or struct that declares it and its declared scope.
	UAF_API void DebugForEachVariable(TFunctionRef<void(const FAnimNextVariableReference&, const FAnimNextParamType&, EUAFVariableScope)> InFunction) const;
#endif

	// Access the memory of the shared variable struct directly.
	template<typename StructType>
	bool AccessVariablesStruct(TFunctionRef<void(StructType&)> InFunction) const
	{
		return AccessVariablesStructInternal(TBaseStructure<StructType>::Get(), [&InFunction](FStructView InStructView)
		{
			InFunction(InStructView.Get<StructType>());
		});
	}

	// Access the memory of the shared variable container directly.
	// @return false if the struct was not present in our set of variable containers, or is an Input struct (written via SetVariable)
	UAF_API bool AccessVariablesStructInternal(const UScriptStruct* InStruct, TFunctionRef<void(FStructView)> InFunction) const;

	// Access the memory of each shared variable struct directly. Input structs are skipped.
	UAF_API void ForEachVariablesStructInternal(TFunctionRef<void(FStructView)> InFunction) const;

	// Find references to all variables of the specified type
	UAF_API void GetAllVariablesOfType(const FAnimNextParamType& InType, TArray<FAnimNextVariableReference>& OutVariables) const;

	// Iterate over all variables calling InFunction
	UAF_API void ForEachVariable(TFunctionRef<bool(FName, const FAnimNextParamType&, int32)> InFunction) const;

	// Access the variable by index directly.
	UAF_API void AccessVariablePropertyByIndex(int32 InIndex, TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction);

	/**
	 * Accesses several variables by their flat index across this instance's containers, with no name lookup or type checks.
	 * Pins each container once per call, where AccessVariablePropertyByIndex pins once per variable.
	 * @param	InIndices			Flat variable indices. InFunction is not called for an index out of range.
	 * @param	InFunction			Function called with each index's position in InIndices, and the variable's property and memory.
	 */
	UAF_API void AccessVariablePropertiesByIndex(TConstArrayView<int32> InIndices, TFunctionRef<void(int32, const FProperty*, TArrayView<uint8>)> InFunction);

	// Access a variable via a FAnimNextVariableReference
	UAF_API EPropertyBagResult AccessVariableProperty(const FAnimNextVariableReference& InVariable, TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction);

	// Variable containers owned by the containing instance
	TArray<TSharedRef<FUAFInstanceVariableContainer>> OwnedVariableContainers;

	// User variables used to operate the graph/module (i.e. does not include variables overriden at this level in the instance hierarchy) 
	TArray<TWeakPtr<FUAFInstanceVariableContainer>> InternalSharedVariableContainers;

	// All shared variables at this scope in the instance hierarchy
	TArray<TWeakPtr<FUAFInstanceVariableContainer>> AllSharedVariableContainers;

	// Map from asset/struct to index in SharedVariableSets
	UPROPERTY(Transient)
	TMap<TObjectPtr<const UObject>, int32> AllSharedVariableContainersMap;

	// Resolution result for the chain: a container slot plus the variable's declared scope
	struct FResolvedContainerSlot
	{
		FUAFInstanceVariableContainer* Container = nullptr;
		int32 VariableIndex = INDEX_NONE;
		EUAFVariableScope Scope = EUAFVariableScope::Internal;
	};

	// Resolves a reference against this instance's containers only (own asset,
	// referenced sources, overrides). Name-only references search containers in order,
	// first hit wins.
	bool ResolveLocalSlot(const FAnimNextVariableReference& InVariable, FResolvedContainerSlot& OutSlot) const;

	// Resolves a reference against instance-visible container storage:
	// 1. this instance's containers (own asset, referenced sources, overrides)
	// 2. ancestor instances' containers (Internal scope only; nearest ancestor wins)
	// 3. the module-wide shared container registry (Internal scope only)
	// Input/Output variables never live in containers; they resolve through their contexts instead.
	bool ResolveContainerSlot(const FAnimNextVariableReference& InVariable, FResolvedContainerSlot& OutSlot) const;

	// Resolves a read of an Input-scope variable through the root input variable
	// context (live value, or the asset's compiled default when no entry exists)
	EPropertyBagResult GetInputVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutResult, const FProperty* InDestProperty = nullptr) const;

	// Mutates an Input-scope variable in place through the root input variable context.
	// InFunction runs under the context lock, so no mutable view escapes. This is the
	// only sanctioned in-module write path to Input storage (module tasks acting for the
	// host, e.g. component pose bindings).
	UAF_API EPropertyBagResult WriteInputVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const;

	// Sets an Input-scope variable's value through the root input variable context.
	// Same sanctioning rationale as WriteInputVariable.
	UAF_API EPropertyBagResult SetInputVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue) const;

	// Reads live Output values for UAF execution, not the externally published snapshot.
	EPropertyBagResult GetOutputVariable(
		const FAnimNextVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TArrayView<uint8> OutResult,
		const FProperty* InDestProperty = nullptr) const;

	// Accesses live Output memory during UAF execution. Requires an exact type match.
	EPropertyBagResult AccessOutputVariable(
		const FAnimNextVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TArrayView<uint8>& OutResult) const;

	// Writes live Output values during UAF execution, applying supported type conversions.
	EPropertyBagResult SetOutputVariable(
		const FAnimNextVariableReference& InVariable,
		const FAnimNextParamType& InType,
		TConstArrayView<uint8> InNewValue) const;

	// Property-based access for bindings that write whole Outputs or nested struct fields.
	EPropertyBagResult AccessOutputVariableProperty(
		const FAnimNextVariableReference& InVariable,
		TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction) const;

	// True if the reference names a variable in the provider asset's own Input bag
	// or in the one collected from its referenced assets
	static bool IsInputDomainVariable(const FAnimNextVariableReference& InVariable);

	// Output references identify the declaring provider, not a referencing asset's combined bag.
	static bool IsOutputDomainVariable(const FAnimNextVariableReference& InVariable);

	// References that already resolve pass through unchanged. Name-only and stale
	// references (e.g. picked before a system asset swap) get requalified by name
	// against the registered Input providers.
	FAnimNextVariableReference ResolveNameOnlyInputVariable(const FAnimNextVariableReference& InVariable) const;

	// Total count of all variables
	int32 NumAllVariables = 0;

	// Total count of all variables used to operate the graph/module
	int32 NumInternalVariables = 0;

	// The instance this data belongs to; set during Initialize. Instances must not
	// relocate after initialization.
	FUAFAssetInstance* OwningInstance = nullptr;

	TSharedPtr<UE::UAF::FUAFOutputVariableContext> OutputContext;
	TArray<TSharedPtr<UE::UAF::FUAFOutputVariableProviderHandle>> OutputProviderHandles;

#if WITH_EDITOR
	// Whether Initialize() has been called at least once
	bool bHasBeenInitialized = false;
#endif
};

template<>
struct TStructOpsTypeTraits<FUAFInstanceVariableData> : public TStructOpsTypeTraitsBase2<FUAFInstanceVariableData>
{
	enum
	{
		WithAddStructReferencedObjects = true,
	};
};
