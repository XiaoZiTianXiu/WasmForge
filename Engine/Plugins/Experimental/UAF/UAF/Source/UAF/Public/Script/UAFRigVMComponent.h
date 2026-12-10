// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAFScriptComponent.h"
#include "RigVMCore/RigVMExecuteContext.h"
#include "UAFRigVMComponent.generated.h"

struct FAnimNextGraphInstance;
struct FAnimNextModuleInstance;
struct FAnimNextRigVMFunctionData;
struct FUAFInstanceVariableContainer;
class UUAFRigVMAsset;

namespace UE::UAF::Tests
{
	struct FOutputBindingTestFixture;
}

namespace UE::UAF
{
	struct FUAFInputVariableContext;
	struct FUAFInputVariableProviderHandle;
	struct FUAFOutputVariableContext;
	struct FUAFOutputVariableProviderHandle;
}

#define UE_API UAF_API

USTRUCT()
struct FUAFRigVMEntry
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<URigVM> VM;

	UPROPERTY(Transient)
	FRigVMExtendedExecuteContext ExtendedExecuteContext;

	// Registration handles for the Input providers this VM reads from. Held for the entry's
	// lifetime; they keep the providers' live storage alive at a stable address for the
	// bound ExternalVariableRuntimeData.
	TArray<TSharedPtr<UE::UAF::FUAFInputVariableProviderHandle>> InputProviderHandles;
	TArray<TSharedPtr<UE::UAF::FUAFOutputVariableProviderHandle>> OutputProviderHandles;
};

// Asset instance component supplying work memory for RigVM execution
USTRUCT()
struct FUAFRigVMComponent : public FUAFScriptComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// Get the RigVM extended execute context
	FRigVMExtendedExecuteContext& GetExtendedExecuteContext()
	{
#if DO_CHECK
		check(bIsInitialized);
#endif
		check(InstanceAssetEntry.ExtendedExecuteContext.VMHash != 0);
		return InstanceAssetEntry.ExtendedExecuteContext;
	}

	// Resolves the function reference, then dispatches into the resulting VM.
	UE_API virtual bool CallFunction(const UE::UAF::FFunctionCall& InCall) override;

	// FUAFScriptComponent interface
	virtual void CallEventByName(TConstStructView<FUAFScriptContextData> InContextData) override
	{
		StaticCallEvent(TStructView<FUAFScriptComponent>(GetScriptStruct(), reinterpret_cast<uint8*>(this)), InContextData);
	}
	virtual TConstArrayView<UE::UAF::FScriptEventInfo> GetScriptEvents() override;

	// Returns the tick groups of the events that write the system's output, read from the asset's compiled
	// RigVM without executing it. Calls from an event into functions and other events are followed, but
	// calls into other assets are not.
	static UE_API TArray<ETickingGroup> GetSystemOutputTickGroups(const UUAFRigVMAsset& InAsset);

private:
	// Calls an event in RigVM with appropriate context setup, possibly using external VMs / execute contexts if needed
	UE_API static void StaticCallEvent(TStructView<FUAFScriptComponent> InScriptComponent, TConstStructView<FUAFScriptContextData> InContextData);

	// FUAFAssetInstanceComponent interface
	virtual void OnBindToInstance() override;

	static bool CallFunctionOnAsset(const FAnimNextRigVMFunctionData& InFunction, UUAFRigVMAsset& InTargetAsset, FRigVMExtendedExecuteContext& InTargetContext, const UE::UAF::FFunctionCall& InCall);

	// Copies an input argument into VM memory; returns false on size/type mismatch the coercion path can't resolve.
	static bool CopyInputArgument(const UE::UAF::FFunctionArg& InputArg, const FProperty* ArgProperty, void* ArgMemory);
	// Copies an output argument out of VM memory; handles float/double, integer-width, and enum/byte coercion. returns false on size/type mismatch the coercion path can't resolve.
	static bool CopyOutputArgument(const UE::UAF::FFunctionArg& OutputArg, const FProperty* ArgProperty, const void* ArgMemory);

	// Handles type-coercion from float<->double, (unsigned)integer-types, and enums (through it underlying storage type), returns false if coercion failed
	static bool CopyArgumentCoerced(const FProperty* SrcProp, const void* SrcMem, int32 SrcSize, const FProperty* DstProp, void* DstMem, int32 DstSize);
	
	static const FAnimNextRigVMFunctionData* FindFunctionData(const UUAFRigVMAsset& Asset, const FAnimNextFunctionReference& Ref);

	// True if we found an appropriate asset and execute context to call the given function / event on.
	bool FindCallTargets(const UObject* InOwnerAsset, UUAFRigVMAsset*& OutTargetAsset, FRigVMExtendedExecuteContext*& OutTargetContext);

	// Prepare a target context for method invocation. Currently sets delta time, owning object, world transform, etc.
	void PrepareTargetExecuteContextForCall(FRigVMExtendedExecuteContext& InTargetContext, TConstStructView<FUAFScriptContextData> InContextData);

	// InContainerVariableCount is the number of container-backed (Internal/Local) variables.
	// The VM's external defs are laid out as [container-backed...][Input...][Output...]. The
	// Input and Output suffixes bind to the live storage of their respective contexts.
	static void InitEntry(
		FUAFRigVMEntry& OutEntry,
		const UUAFRigVMAsset* InAsset,
		TConstArrayView<TSharedRef<FUAFInstanceVariableContainer>> InContainers,
		int32 InContainerVariableCount,
		const TSharedPtr<UE::UAF::FUAFInputVariableContext>& InInputContext,
		const TSharedPtr<UE::UAF::FUAFOutputVariableContext>& InOutputContext);

	// Returned pointer remains valid across subsequent array growth (entries live on the heap behind TSharedPtr indirection).
	FUAFRigVMEntry* GetOrCreateReferencedAssetEntry(const UObject* InReferencedAsset, const FUAFAssetInstance& InCallingInstance);

	friend FAnimNextGraphInstance;
	friend FAnimNextModuleInstance;
	friend UE::UAF::Tests::FOutputBindingTestFixture;

	// Cached events
	TArray<UE::UAF::FScriptEventInfo> ImplementedEvents;

	// VM context for the host instance's own asset
	UPROPERTY(Transient)
	FUAFRigVMEntry InstanceAssetEntry;

	// Dispatch-only entries for cross-VM calls into referenced assets. TSharedPtr storage keeps memory stable across array resizing
	TArray<TSharedPtr<FUAFRigVMEntry>> ReferencedAssetEntries;

	UPROPERTY(Transient)
	TMap<TObjectPtr<const UObject>, int32> ReferencedAssetEntryIndexByAsset;

#if DO_CHECK
	// Flag for initialization checks
	bool bIsInitialized = false;
#endif
};

#undef UE_API
