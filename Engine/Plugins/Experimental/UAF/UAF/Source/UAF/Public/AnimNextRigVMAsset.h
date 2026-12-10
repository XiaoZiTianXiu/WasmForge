// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigVMCore/RigVMExecuteContext.h"
#include "RigVMHost.h"
#include "Param/ParamType.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFVariableScope.h"
#include "AnimNextRigVMAsset.generated.h"

#define UE_API UAF_API

class UUAFRigVMAsset;
class UAnimNextVariableEntry;
class UUAFRigVMAssetEditorData;
class UAnimNextAnimGraphSettings;
struct FUAFAssetInstance;
struct FUAFInstanceVariableContainer;
struct FUAFInstanceVariableData;
struct FAnimNextRigVMFunctionData;
struct FUAFRigVMComponent;
struct FUAFAssetInstanceComponent;
struct FUAFRigVMSystemScriptEventsComponent;

namespace UE::UAF
{
	struct FAnimGraphBuilderContext;
	struct FSystemBuilderContext;
	struct FModuleEventTickFunction;
	struct FVariableOverrides;
	struct FInjectionInfo;
}

namespace UE::UAF::Tests
{
	class FSystemReference_Creation;
	struct FInputVariableContextTestFixture;
	struct FOutputVariableContextTestFixture;
	struct FOutputBindingTestFixture;
	struct FInternalVariableRegistryTestFixture;
	struct FRigVMComponentScriptEventsTestFixture;
	struct FAssetParameterBindingsTestFixture;
	struct FAssetParameterBindingsRefreshTestFixture;
}

namespace UE::UAF::UncookedOnly
{
	struct FUtils;
	class FCompilationScope;
}

#if WITH_EDITORONLY_DATA
UENUM(BlueprintType)
enum class EAnimNextRigVMAssetState : uint8
{
	CompiledWithErrors,
	CompiledWithWarnings,
	CompiledWithSuccess,
	Invalid
};
#endif // WITH_EDITORONLY_DATA

/** Base class for all AnimNext assets that can host RigVM logic */
UCLASS(MinimalAPI, Abstract)
class UUAFRigVMAsset : public URigVMHost
{
	GENERATED_BODY()

protected:
	friend class UAnimNextVariableEntry;
	friend class UUAFRigVMAssetEditorData;
	friend class UAnimNextWorkspaceEditorMode;
	friend UAnimNextAnimGraphSettings;
	friend FUAFRigVMComponent;
	friend FUAFRigVMSystemScriptEventsComponent;
	friend struct UE::UAF::FModuleEventTickFunction;
	friend struct UE::UAF::UncookedOnly::FUtils;
	friend FUAFInstanceVariableData;
	friend UE::UAF::FInjectionInfo;
	friend UE::UAF::FAnimGraphBuilderContext;
	friend UE::UAF::FSystemBuilderContext;
	friend UE::UAF::UncookedOnly::FCompilationScope;
	friend UE::UAF::Tests::FSystemReference_Creation;
	friend UE::UAF::Tests::FInputVariableContextTestFixture;
	friend UE::UAF::Tests::FOutputVariableContextTestFixture;
	friend UE::UAF::Tests::FOutputBindingTestFixture;
	friend UE::UAF::Tests::FInternalVariableRegistryTestFixture;
	friend UE::UAF::Tests::FRigVMComponentScriptEventsTestFixture;
	friend UE::UAF::Tests::FAssetParameterBindingsTestFixture;
	friend UE::UAF::Tests::FAssetParameterBindingsRefreshTestFixture;
	friend FUAFAssetInstance;
	friend class UUAFTestBlueprintLibrary;
	friend class UUAFRigVMAssetLibrary;
	friend struct FAnimNextModuleInstance;

	UE_API UUAFRigVMAsset(const FObjectInitializer& ObjectInitializer);

	// UObject interface
	UE_API virtual void BeginDestroy() override;
	UE_API virtual void Serialize(FArchive& Ar) override;
	UE_API virtual void PostLoad() override;
	UE_API virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
	UE_API virtual void PreDuplicate(FObjectDuplicationParameters& DupParams) override;
	UE_API virtual void PostRename(UObject* OldOuter, const FName OldName) override;
#if WITH_EDITORONLY_DATA
	virtual UObject* GetEditorOnlyData() override { return EditorData; }
	virtual const UObject* GetEditorOnlyData() const override { return EditorData; }
#endif

public:
	// Get the defaults bag for Internal- and Local-scope variables.
	const FInstancedPropertyBag& GetInternalVariableDefaults() const { return VariableDefaults; }

	// Get the defaults bag for Input-scope variables.
	const FInstancedPropertyBag& GetInputVariableDefaults() const { return InputVariableDefaults; }
	const FInstancedPropertyBag& GetReferencedInputVariableDefaults() const { return ReferencedInputVariableDefaults; }

	const FInstancedPropertyBag& GetOutputVariableDefaults() const
	{
		return OutputVariableDefaults;
	}

	const FInstancedPropertyBag& GetReferencedOutputVariableDefaults() const
	{
		return ReferencedOutputVariableDefaults;
	}

	// Get the declared scope of a variable compiled into this asset.
	// Unknown names return Internal (assets compiled before scope data existed only
	// contain cross-asset-visible and Local variables).
	UE_API EUAFVariableScope GetVariableScope(FName InVariableName) const;

	// Get the index of a variable in the compiled VariableDefaults layout, INDEX_NONE
	// if absent. Shared by every container instantiated from this asset.
	UE_API int32 GetVariableIndexByName(FName InVariableName) const;

	// Find a variable's compiled property descriptor by name across the Internal/Local, Input
	// and Output bags. Null if the variable is not compiled into this asset.
	UE_API const FPropertyBagPropertyDesc* FindVariableDescByName(FName InVariableName) const;

	// Get the RigVM object we host
	const URigVM* GetRigVM() const { return RigVM; }

	// Get the injection site used when a request names none. None when the asset does not declare one.
	const FAnimNextVariableReference& GetDefaultInjectionSite() const { return DefaultInjectionSite; }

#if WITH_EDITOR
	// Delegate called in editor when an asset's compilation has started (i.e. asset data that instances rely on is going to change)
	using FOnCompileJobEvent = TTSMulticastDelegate<void(UUAFRigVMAsset*)>;
	static UE_API FOnCompileJobEvent& OnCompileJobStarted();

	// Delegate called in editor when an asset's compilation has finished (and instances can be re-allocated)
	static UE_API FOnCompileJobEvent& OnCompileJobFinished();
#endif

	// Helper to ensure consistent ordered visiting of referenced assets, use when populating variable containers
	UE_API void VisitReferencedVariableSources(TFunctionRef<bool(const UObject* InReferencedVariableSource)> VistorFunc) const;
	
	// Get all the assets whose variables we will reference/instance at runtime, use VisitReferencedVariableSources if iterating variables
	TConstArrayView<TObjectPtr<const UUAFRigVMAsset>> GetReferencedVariableAssets() const { return ReferencedVariableAssets; }
	
	// Get all the native structs whose variables we will reference/instance at runtime, use VisitReferencedVariableSources if iterating variables
	TConstArrayView<TObjectPtr<const UScriptStruct>> GetReferencedVariableStructs() const { return ReferencedVariableStructs; }

	// Get all the IRigVMRuntimeAssetInterfaces whose variables we will reference/instance at runtime, use VisitReferencedVariableSources if iterating variables
	TConstArrayView<TScriptInterface<const IRigVMRuntimeAssetInterface>> GetReferencedVariableRigVMAssets() const { return ReferencedVariableRigVMAssets; }

private:
	// URigVMHost interface
	UE_API virtual TArray<FRigVMExternalVariable> GetExternalVariablesImpl(bool bFallbackToBlueprint) const;
	
protected:
	// The ExtendedExecuteContext object holds the common work data used by the RigVM internals. It is populated during the initial VM initialization.
	// Each instance of an AnimGraph requires a copy of this context and a call to initialize the VM instance with the context copy, 
	// so the cached memory handles are updated to the correct memory addresses.
	// This context is used as a reference to copy the common data for all instances created.
	UPROPERTY(Transient)
	FRigVMExtendedExecuteContext ExtendedExecuteContext;

	UPROPERTY()
	TObjectPtr<URigVM> RigVM;

	// Variables and their defaults for the Internal and Local scopes. Input-scope
	// variables live in InputVariableDefaults instead.
	UPROPERTY()
	FInstancedPropertyBag VariableDefaults;

	// Defaults for Input-scope variables. Kept separate from VariableDefaults because
	// Input variables have root-context lifetime while Internal/Local have instance lifetime.
	UPROPERTY()
	FInstancedPropertyBag InputVariableDefaults;

	// Referenced providers' Input-scope declarations; the first declaration of a name wins.
	// Compilation snapshots the providers' live declarations so the external set matches
	// this asset's bytecode.
	UPROPERTY()
	FInstancedPropertyBag ReferencedInputVariableDefaults;

	// Compiled defaults for Output-scope variables. Each running System instantiates
	// them in its FUAFOutputVariableContext, shared by all consumers of this provider.
	// They are excluded from VariableDefaults and cannot be overridden per instance.
	UPROPERTY()
	FInstancedPropertyBag OutputVariableDefaults;

	UPROPERTY()
	FInstancedPropertyBag ReferencedOutputVariableDefaults;

	// Declared scope of every variable compiled into this asset (all bags), keyed by name
	UPROPERTY()
	TMap<FName, EUAFVariableScope> VariableScopes;

	// Cached name -> index into the compiled VariableDefaults layout. Built on load
	// and after variable compilation (game thread), read lock-free at runtime.
	TMap<FName, int32> VariableNameToIndex;

	UE_API void RebuildVariableNameIndex();

	// Synthesizes scopes for assets saved before scope data existed:
	// CPF_NativeAccessSpecifierPublic -> Internal, else Local. No-op once VariableScopes
	// is populated.
	UE_API void InitializeVariableScopesFromLegacyData();

	// Variables property bag (including all variables from referenced assets, as external variables need stable property ptrs). 
	// Default values are not valid, this is just stored here for FProperty stability
	UPROPERTY()
	FInstancedPropertyBag CombinedPropertyBag;

	// All the assets whose variables we will reference/instance at runtime
	UPROPERTY()
	TArray<TObjectPtr<const UUAFRigVMAsset>> ReferencedVariableAssets;

	// All the native structs whose variables we will reference/instance at runtime
	UPROPERTY()
	TArray<TObjectPtr<const UScriptStruct>> ReferencedVariableStructs;

	// All the IRigVMRuntimeAssetInterface whose variables we will reference/instance at runtime
	UPROPERTY()
	TArray<TScriptInterface<const IRigVMRuntimeAssetInterface>> ReferencedVariableRigVMAssets;

	// All the natively-callable RigVM functions
	UPROPERTY()
	TArray<FAnimNextRigVMFunctionData> FunctionData;

	// Reference to the default injection site
	UPROPERTY()
	FAnimNextVariableReference DefaultInjectionSite;

	// Default components that are required for instances of this asset
	UPROPERTY()
	TArray<TInstancedStruct<FUAFAssetInstanceComponent>> Components;

#if WITH_EDITORONLY_DATA
	UPROPERTY(VisibleAnywhere, Instanced, Category = "Editor Data", meta = (ShowInnerProperties))
	TObjectPtr<UObject> EditorData;

	UPROPERTY(transient)
	EAnimNextRigVMAssetState CompilationState = EAnimNextRigVMAssetState::CompiledWithSuccess;
#endif

#if WITH_EDITOR
	mutable TOptional<TArray<FRigVMExternalVariable>> CachedExternalVariables;
#endif
};

#undef UE_API
