// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Script/UAFRigVMComponent.h"

#include "AnimNextExecuteContext.h"
#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMFunctionData.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "RigVMRuntimeAsset.h"
#include "UAFAssetInstance.h"
#include "Misc/Optional.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/UAFMeshTransformComponent.h"
#include "Module/UAFModuleInstanceComponent.h"
#include "Param/ParamType.h"
#include "Variables/UAFInstanceVariableContainer.h"
#include "Variables/UAFInstanceVariableData.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFNativeInputVariables.h"
#include "Variables/UAFOutputVariableContext.h"
#include "Variables/UAFVariableTypeConversion.h"
#include "StructUtils/PropertyBag.h"
#include "StructUtils/StructUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFRigVMComponent)

namespace UE::UAF::Private
{

// Binds the trailing Input-scope external defs to the input variable context's live storage;
// no per-instance copy. Falls back to the compiled Input defaults when no live context is
// reachable.
static void BindInputExternalVariables(FUAFRigVMEntry& OutEntry, const UUAFRigVMAsset* InAsset, TConstArrayView<FRigVMExternalVariableDef> InExternalVariableDefs, int32 InContainerVariableCount, int32 InNumInputExternals, const TSharedPtr<FUAFInputVariableContext>& InInputContext, TArray<FRigVMExternalVariableRuntimeData>& OutRuntimeData)
{
	// Providers in the same order the externals were appended: own asset first, then each
	// referenced asset, then each referenced native struct.
	TArray<const UObject*, TInlineAllocator<4>> Providers;
	Providers.Add(InAsset);
	for (const UUAFRigVMAsset* ReferencedAsset : InAsset->GetReferencedVariableAssets())
	{
		if (ReferencedAsset != nullptr)
		{
			Providers.AddUnique(ReferencedAsset);
		}
	}
	for (const UScriptStruct* ReferencedStruct : InAsset->GetReferencedVariableStructs())
	{
		if (ReferencedStruct != nullptr)
		{
			Providers.AddUnique(ReferencedStruct);
		}
	}

	// Register each provider once and keep its handle alive on the entry, so the shared
	// storage it points at stays alive at a stable address.
	TMap<const UObject*, TSharedPtr<FUAFInputVariableProviderHandle>> HandleByProvider;
	if (InInputContext.IsValid())
	{
		HandleByProvider.Reserve(Providers.Num());
		for (const UObject* Provider : Providers)
		{
			TSharedPtr<FUAFInputVariableProviderHandle> Handle = InInputContext->RegisterVariables(Provider);
			HandleByProvider.Add(Provider, Handle);
			if (Handle.IsValid())
			{
				OutEntry.InputProviderHandles.Add(MoveTemp(Handle));
			}
		}
	}

	for (int32 InputIndex = 0; InputIndex < InNumInputExternals; ++InputIndex)
	{
		const FName VariableName = InExternalVariableDefs[InContainerVariableCount + InputIndex].GetName();

		uint8* Memory = nullptr;
		for (const UObject* Provider : Providers)
		{
			const FInstancedPropertyBag* InputDefaultsPtr = FUAFInputVariableContext::GetProviderInputDefaults(Provider);
			if (InputDefaultsPtr == nullptr)
			{
				continue;
			}
			const FInstancedPropertyBag& InputDefaults = *InputDefaultsPtr;
			const UPropertyBag* InputBag = InputDefaults.GetPropertyBagStruct();
			const FPropertyBagPropertyDesc* Desc = InputBag != nullptr ? InputBag->FindPropertyDescByName(VariableName) : nullptr;
			if (Desc == nullptr)
			{
				continue;
			}

			// First provider that declares the name owns it (matches the append dedup).
			if (const TSharedPtr<FUAFInputVariableProviderHandle>* Handle = HandleByProvider.Find(Provider))
			{
				if (Handle->IsValid())
				{
					Memory = (*Handle)->GetLiveVariableMemory(VariableName);
				}
			}
			if (Memory == nullptr)
			{
				Memory = const_cast<uint8*>(Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(InputDefaults.GetValue().GetMemory()));
			}
			break;
		}

		// An Input external that resolves to no provider would bind null memory. Abort; the short
		// runtime-data array trips InitEntry's count guard and the VM stays uninitialized.
		if (Memory == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent: Input external '%ls' on '%ls' resolved to no provider; aborting external binding.", *VariableName.ToString(), *InAsset->GetFName().ToString());
			return;
		}

		OutRuntimeData.Emplace(Memory);
	}
}

// Writable external variables must never fall back to compiled defaults.
static void BindOutputExternalVariables(
	FUAFRigVMEntry& OutEntry,
	const UUAFRigVMAsset* InAsset,
	TConstArrayView<FRigVMExternalVariableDef> InExternalVariableDefs,
	int32 InOutputBaseIndex,
	int32 InNumOutputExternals,
	const TSharedPtr<FUAFOutputVariableContext>& InOutputContext,
	TArray<FRigVMExternalVariableRuntimeData>& OutRuntimeData)
{
	// Keep handles on this VM entry as well as on the owning asset instance.
	TArray<const UUAFRigVMAsset*, TInlineAllocator<4>> Providers;
	Providers.Add(InAsset);
	for (const UUAFRigVMAsset* Provider : InAsset->GetReferencedVariableAssets())
	{
		if (Provider)
		{
			Providers.AddUnique(Provider);
		}
	}
	TMap<const UUAFRigVMAsset*, TSharedPtr<FUAFOutputVariableProviderHandle>> Handles;
	if (InOutputContext)
	{
		for (const UUAFRigVMAsset* Provider : Providers)
		{
			if (TSharedPtr<FUAFOutputVariableProviderHandle> Handle = InOutputContext->RegisterVariables(Provider))
			{
				Handles.Add(Provider, Handle);
				OutEntry.OutputProviderHandles.Add(MoveTemp(Handle));
			}
		}
	}
	for (int32 Index = 0; Index < InNumOutputExternals; ++Index)
	{
		const FRigVMExternalVariableDef& Def = InExternalVariableDefs[InOutputBaseIndex + Index];
		uint8* Memory = nullptr;
		for (const UUAFRigVMAsset* Provider : Providers)
		{
			const FPropertyBagPropertyDesc* Desc = Provider->GetOutputVariableDefaults().FindPropertyDescByName(Def.GetName());
			if (!Desc)
			{
				continue;
			}
			if (Def.GetProperty() && Def.GetProperty()->SameType(Desc->CachedProperty))
			{
				if (TSharedPtr<FUAFOutputVariableProviderHandle>* Handle = Handles.Find(Provider))
				{
					Memory = (*Handle)->GetLiveVariableMemory(Def.GetName());
				}
			}
			break;
		}
		if (!Memory)
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent: Output '%ls' on '%ls' has no compatible live storage.", *Def.GetName().ToString(), *InAsset->GetName());
			return;
		}
		OutRuntimeData.Emplace(Memory);
	}
}

} // namespace UE::UAF::Private

void FUAFRigVMComponent::InitEntry(
	FUAFRigVMEntry& OutEntry,
	const UUAFRigVMAsset* InAsset,
	TConstArrayView<TSharedRef<FUAFInstanceVariableContainer>> InContainers,
	int32 InContainerVariableCount,
	const TSharedPtr<UE::UAF::FUAFInputVariableContext>& InInputContext,
	const TSharedPtr<UE::UAF::FUAFOutputVariableContext>& InOutputContext)
{
	OutEntry.InputProviderHandles.Reset();
	OutEntry.OutputProviderHandles.Reset();

	OutEntry.VM = InAsset->RigVM;
	if (OutEntry.VM == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::InitEntry: VM is not valid.");
		return;
	}

	OutEntry.ExtendedExecuteContext = InAsset->GetRigVMExtendedExecuteContext();

	// A failed bind leaves the entry without a VM, so nothing executes against unbound memory.
	auto FailBind = [&OutEntry]()
	{
		OutEntry.VM = nullptr;
		OutEntry.InputProviderHandles.Reset();
		OutEntry.OutputProviderHandles.Reset();
	};

	const TArray<FRigVMExternalVariableDef>& ExternalVariableDefs = OutEntry.VM->GetExternalVariableDefs();
	const int32 NumExternalVariables = ExternalVariableDefs.Num();

	// External defs are laid out as [Internal/Local...][Input...][Output...].
	// The context-backed suffixes follow the assembled container prefix.
	if (!ensure(InContainerVariableCount <= NumExternalVariables))
	{
		UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::InitEntry: '%ls' container variable count (%d) exceeds external variable count (%d).", *InAsset->GetFName().ToString(), InContainerVariableCount, NumExternalVariables);
		FailBind();
		return;
	}
	const int32 NumDeclaredInputs = InAsset->GetInputVariableDefaults().GetNumPropertiesInBag()
		+ InAsset->GetReferencedInputVariableDefaults().GetNumPropertiesInBag();
	const int32 NumOutputExternals = InAsset->GetOutputVariableDefaults().GetNumPropertiesInBag()
		+ InAsset->GetReferencedOutputVariableDefaults().GetNumPropertiesInBag();
	// Preserve the shipped Internal-before-Input name deduplication contract. Outputs
	// cannot overlap either domain, so their compiled suffix has an exact size.
	const int32 NumInputExternals = NumExternalVariables - InContainerVariableCount - NumOutputExternals;
	if (NumInputExternals < 0 || NumInputExternals > NumDeclaredInputs)
	{
		UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent: stale Input/Output external layout on '%ls'.", *InAsset->GetName());
		FailBind();
		return;
	}

	if (NumExternalVariables > 0)
	{
		TArray<FRigVMExternalVariableRuntimeData> ExternalVariableRuntimeData;
		ExternalVariableRuntimeData.Reserve(NumExternalVariables);
		int32 CurrentBaseIndex = 0;
		for (const TSharedRef<FUAFInstanceVariableContainer>& Container : InContainers)
		{
			TConstArrayView<FRigVMExternalVariableDef> DefsForSet(ExternalVariableDefs.GetData() + CurrentBaseIndex, Container->NumVariables);
			Container->GetRigVMMemoryForVariables(DefsForSet, ExternalVariableRuntimeData);
			CurrentBaseIndex += Container->NumVariables;
		}

		if (NumInputExternals > 0)
		{
			UE::UAF::Private::BindInputExternalVariables(OutEntry, InAsset, ExternalVariableDefs, InContainerVariableCount, NumInputExternals, InInputContext, ExternalVariableRuntimeData);
		}

		if (NumOutputExternals > 0)
		{
			UE::UAF::Private::BindOutputExternalVariables(OutEntry, InAsset, ExternalVariableDefs, InContainerVariableCount + NumInputExternals, NumOutputExternals, InOutputContext, ExternalVariableRuntimeData);
		}

		// A container or context bind may bail out mid-populate on a name/type skew.
		// Binding mismatched memory would corrupt VM execution, so leave the VM without
		// runtime data.
		if (ExternalVariableRuntimeData.Num() != NumExternalVariables)
		{
			UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::InitEntry: '%ls' assembled %d external runtime entries but expected %d - VM left uninitialized.", *InAsset->GetFName().ToString(), ExternalVariableRuntimeData.Num(), NumExternalVariables);
			FailBind();
			return;
		}
		OutEntry.ExtendedExecuteContext.ExternalVariableRuntimeData = MoveTemp(ExternalVariableRuntimeData);
	}

	OutEntry.VM->InitializeInstance(OutEntry.ExtendedExecuteContext);
	OutEntry.ExtendedExecuteContext.SetVM(OutEntry.VM);
}

void FUAFRigVMComponent::OnBindToInstance()
{
	FUAFAssetInstance& AssetInstance = GetAssetInstance();
	const UUAFRigVMAsset* Asset = AssetInstance.GetAsset<UUAFRigVMAsset>();

	TArray<TSharedRef<FUAFInstanceVariableContainer>, TInlineAllocator<4>> Pinned;
	Pinned.Reserve(AssetInstance.Variables.InternalSharedVariableContainers.Num());
	for (const TWeakPtr<FUAFInstanceVariableContainer>& WeakContainer : AssetInstance.Variables.InternalSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> PinnedContainer = WeakContainer.Pin();
		if (!PinnedContainer.IsValid())
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::OnBindToInstance: invalid shared-variable container on '%ls' — aborting init to avoid partial-populate", *(Asset ? Asset->GetFName().ToString() : FString(TEXT("(null asset)"))));
			return;
		}
		Pinned.Add(PinnedContainer.ToSharedRef());
	}

	TSharedPtr<UE::UAF::FUAFInputVariableContext> InputContext;
	if (FAnimNextModuleInstance* RootInstance = AssetInstance.GetRootInstance())
	{
		InputContext = RootInstance->GetInputVariableContext();
	}

	InitEntry(InstanceAssetEntry, Asset, Pinned, AssetInstance.Variables.NumInternalVariables, InputContext, AssetInstance.Variables.OutputContext);

#if DO_CHECK
	bIsInitialized = true;
#endif
}

bool FUAFRigVMComponent::CallFunction(const UE::UAF::FFunctionCall& InCall)
{
#if DO_CHECK
	if (!ensure(bIsInitialized))
	{
		return false;
	}
#endif

	if (InstanceAssetEntry.VM == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::CallFunction: instance asset entry not initialized (VM is null) — dispatch '%ls' rejected", *InCall.Function.GetDebugName());
		return false;
	}

	UUAFRigVMAsset* TargetAsset = nullptr;
	FRigVMExtendedExecuteContext* TargetContext = nullptr;
	if (!FindCallTargets(InCall.Function.GetObject(), TargetAsset, TargetContext))
	{
		UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::CallFunction: failed to resolve target for function '%ls'.", *InCall.Function.GetDebugName());
		return false;
	}

	// TODO: cache the resolved (TargetAsset, TargetContext, Function) by FunctionReference (thread_local or per-component) to short-circuit subsequent calls.
	const FAnimNextRigVMFunctionData* Function = FindFunctionData(*TargetAsset, InCall.Function);
	if (Function == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::CallFunction: function '%ls' not found on asset '%ls'.", *InCall.Function.GetDebugName(), *TargetAsset->GetFName().ToString());
		return false;
	}

	// Private functions get wrapper events for intra-asset dispatch but are prohibited from being called as cross-vm.
	FUAFAssetInstance& AssetInstance = GetAssetInstance();
	if (!Function->bIsPublic && AssetInstance.GetAsset<UUAFRigVMAsset>() != TargetAsset)
	{
		UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunction: refusing cross-asset dispatch of private function '%ls.%ls'.", *TargetAsset->GetFName().ToString(), *Function->Name.ToString());
		return false;
	}

	// Cross-VM dispatch: give the target VM's context the caller's frame state (delta time, owning object, draw interface).
	// Functions run on the System's delta time, as hosted instances have none; Get Scaled Delta Time gives the node-scaled one.
	FRigVMExtendedExecuteContext* DeltaTimeSource = &InstanceAssetEntry.ExtendedExecuteContext;
	if (FAnimNextModuleInstance* RootInstance = AssetInstance.GetRootInstance(); RootInstance != nullptr && RootInstance != &AssetInstance)
	{
		FUAFRigVMComponent* RootComponent = RootInstance->TryGetComponent<FUAFRigVMComponent>();
		if (RootComponent != nullptr && RootComponent->InstanceAssetEntry.VM != nullptr)
		{
			DeltaTimeSource = &RootComponent->InstanceAssetEntry.ExtendedExecuteContext;
		}
	}
	const float DeltaTime = DeltaTimeSource->GetPublicDataSafe<FAnimNextExecuteContext>().GetDeltaTime<float>();
	FUAFAssetContextData ContextData(AssetInstance, Function->EventName, DeltaTime);

	// Taken before the target context is prepared, so a call into a System function made mid-event, or a re-entrant call made while
	// the target VM runs (e.g. GetValue from an anim node), leaves the target's frame state as it found it. Matches the InvokeEntry opcode.
	FRigVMExecuteContext& TargetPublicData = TargetContext->GetPublicData<>();
	TGuardValue<FRigVMExecuteContext> PublicDataGuard(TargetPublicData, TargetPublicData);
	PrepareTargetExecuteContextForCall(*TargetContext, ContextData);
	UE::UAF::FScopedExecuteContextData ContextDataScope(TargetContext->GetPublicDataSafe<FAnimNextExecuteContext>(), ContextData);

	return CallFunctionOnAsset(*Function, *TargetAsset, *TargetContext, InCall);
}

bool FUAFRigVMComponent::CallFunctionOnAsset(const FAnimNextRigVMFunctionData& Function, UUAFRigVMAsset& InTargetAsset, FRigVMExtendedExecuteContext& InTargetContext, const UE::UAF::FFunctionCall& InCall)
{
	const int32 NumInputs = InCall.Inputs.Num();

	// A single output named NAME_None receives the function's only output, whatever that output is called.
	const bool bIsSingleDefaultOutput = InCall.Outputs.Num() == 1 && InCall.Outputs[0].Name.IsNone();

	URigVM* VM = InTargetAsset.RigVM;
	const TArray<FRigVMExternalVariableDef>& ExternalVariableDefs = VM->GetExternalVariableDefs();
	const TArray<FRigVMExternalVariableRuntimeData>& ExternalVariableRuntimeData = InTargetContext.ExternalVariableRuntimeData;

	// Checks the storage of every argument up front, so the copies below can use it unchecked.
	const int32 NumArguments = static_cast<int32>(Function.NumberOfArguments());
	int32 NumDeclaredInputs = 0;
	for (int32 ArgumentIndex = 0; ArgumentIndex < NumArguments; ++ArgumentIndex)
	{
		const FArgumentIndexAndDirection Argument = Function.ArgumentIndexAndDirection(ArgumentIndex);
		const int32 ExternalVariableIndex = Argument.GetIndex();
		if (!ExternalVariableDefs.IsValidIndex(ExternalVariableIndex) || !ExternalVariableRuntimeData.IsValidIndex(ExternalVariableIndex)
			|| ExternalVariableDefs[ExternalVariableIndex].GetProperty() == nullptr || ExternalVariableRuntimeData[ExternalVariableIndex].Memory == nullptr)
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: stale external-variable index %d for '%ls'", ExternalVariableIndex, *Function.Name.ToString());
			return false;
		}
		NumDeclaredInputs += Argument.IsInput() ? 1 : 0;
	}

	// A call that passes no arguments at all runs the function with whatever its input storage holds.
	// Any other call must pass every declared input, and inputs are matched by name below, so a matching count means each one gets a value.
	const bool bPassesNoArguments = NumInputs == 0 && InCall.Outputs.IsEmpty();
	if (!bPassesNoArguments && NumInputs != NumDeclaredInputs)
	{
		UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: '%ls' declares %d inputs but %d were passed", *Function.Name.ToString(), NumDeclaredInputs, NumInputs);
		return false;
	}

	auto MatchArgument = [&Function](FName InName, bool bInIsInput, TArray<int32, TInlineAllocator<8>>& InOutExternalVariableIndices)
	{
		const TOptional<FArgumentIndexAndDirection> Argument = Function.FindArgument(InName);
		if (!Argument.IsSet())
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: '%ls.%ls' passed but function declares no such argument", *Function.Name.ToString(), *InName.ToString());
			return false;
		}
		if (Argument->IsInput() != bInIsInput)
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: '%ls.%ls' passed as %ls but function declares it as %ls", *Function.Name.ToString(), *InName.ToString(),
				bInIsInput ? TEXT("input") : TEXT("output"), bInIsInput ? TEXT("output") : TEXT("input"));
			return false;
		}
		const int32 ExternalVariableIndex = Argument->GetIndex();
		if (InOutExternalVariableIndices.Contains(ExternalVariableIndex))
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: '%ls.%ls' passed more than once", *Function.Name.ToString(), *InName.ToString());
			return false;
		}
		InOutExternalVariableIndices.Add(ExternalVariableIndex);
		return true;
	};

	TArray<int32, TInlineAllocator<8>> InputExternalVariableIndices;
	for (const UE::UAF::FFunctionArg& InputArgument : InCall.Inputs)
	{
		if (!MatchArgument(InputArgument.Name, true, InputExternalVariableIndices))
		{
			return false;
		}
	}

	TArray<int32, TInlineAllocator<8>> OutputExternalVariableIndices;
	if (bIsSingleDefaultOutput)
	{
		const TOptional<FArgumentIndexAndDirection> SingleOutput = Function.FindSingleOutput();
		if (!SingleOutput.IsSet())
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: single-output dispatch into '%ls' expects exactly one output arg", *Function.Name.ToString());
			return false;
		}
		OutputExternalVariableIndices.Add(static_cast<int32>(SingleOutput->GetIndex()));
	}
	else
	{
		for (const UE::UAF::FFunctionArg& OutputArgument : InCall.Outputs)
		{
			if (!MatchArgument(OutputArgument.Name, false, OutputExternalVariableIndices))
			{
				return false;
			}
		}
	}

	for (int32 InputIndex = 0; InputIndex < NumInputs; ++InputIndex)
	{
		const int32 ExternalVariableIndex = InputExternalVariableIndices[InputIndex];
		const FProperty* DestProp = ExternalVariableDefs[ExternalVariableIndex].GetProperty();
		void* DestMem = ExternalVariableRuntimeData[ExternalVariableIndex].Memory;
		if (!CopyInputArgument(InCall.Inputs[InputIndex], DestProp, DestMem))
		{
			UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: input copy-in failed for '%ls.%ls'", *Function.Name.ToString(), *InCall.Inputs[InputIndex].Name.ToString());
			return false;
		}
	}

	// CallFunction guards the public context data, from before it prepared the context
	VM->ExecuteVM(InTargetContext, Function.EventName);

	for (int32 OutputIndex = 0; OutputIndex < InCall.Outputs.Num(); ++OutputIndex)
	{
		const int32 ExternalVariableIndex = OutputExternalVariableIndices[OutputIndex];
		const FProperty* SrcProp = ExternalVariableDefs[ExternalVariableIndex].GetProperty();
		const void* SrcMem = ExternalVariableRuntimeData[ExternalVariableIndex].Memory;
		if (!CopyOutputArgument(InCall.Outputs[OutputIndex], SrcProp, SrcMem))
		{
			if (bIsSingleDefaultOutput)
			{
				UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: single-output copy-out failed for '%ls'", *Function.Name.ToString());
			}
			else
			{
				UE_LOGF(LogAnimation, Error, "FUAFRigVMComponent::CallFunctionOnAsset: output copy-out failed for '%ls.%ls'", *Function.Name.ToString(), *InCall.Outputs[OutputIndex].Name.ToString());
			}
			return false;
		}
	}

	return true;
}

bool FUAFRigVMComponent::CopyArgumentCoerced(const FProperty* SrcProp, const void* SrcMem, int32 SrcSize, const FProperty* DstProp, void* DstMem, int32 DstSize)
{
	// Both sides reflected: convert as variable and sub-property bindings do, plus the object downcast below.
	if (SrcProp != nullptr && DstProp != nullptr)
	{
		if (UE::UAF::Private::CopyPropertyValueCoerced(SrcProp, SrcMem, DstProp, DstMem))
		{
			return true;
		}

		// Conversion only allows object upcasts, but a value typed as a base class can still reference an object of the destination's class.
		// Only hard object references take this path, so class, soft and weak destinations keep the conversion's rules.
		const FObjectProperty* SrcObject = CastField<FObjectProperty>(SrcProp);
		const FObjectProperty* DstObject = CastField<FObjectProperty>(DstProp);
		if (SrcObject != nullptr && DstObject != nullptr && !DstObject->IsA<FClassProperty>())
		{
			UObject* Object = SrcObject->GetObjectPropertyValue(SrcMem);
			if (Object == nullptr || DstObject->PropertyClass == nullptr || Object->IsA(DstObject->PropertyClass))
			{
				DstObject->SetObjectPropertyValue(DstMem, Object);
				return true;
			}
		}

		UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::CopyArgumentCoerced: '%ls' (%ls) can't convert to '%ls' (%ls).",
			*SrcProp->GetName(), *SrcProp->GetClass()->GetName(),
			*DstProp->GetName(), *DstProp->GetClass()->GetName());
		return false;
	}

	// A side has no reflection info: the caller opted into a raw fixed-size copy, which is only safe for plain old data
	const FProperty* TypedProperty = SrcProp != nullptr ? SrcProp : DstProp;
	const bool bIsPlainOldData = TypedProperty == nullptr || TypedProperty->HasAnyPropertyFlags(CPF_IsPlainOldData);
	if (bIsPlainOldData && DstSize > 0 && DstSize == SrcSize)
	{
		FMemory::Memcpy(DstMem, SrcMem, SrcSize);
		return true;
	}

	UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::CopyArgumentCoerced: can't raw-copy src %ls (%d bytes) into dst %ls (%d bytes), since a raw copy needs matching sizes and a typed side that is plain old data.",
		SrcProp ? *SrcProp->GetClass()->GetName() : TEXT("(raw)"), SrcSize,
		DstProp ? *DstProp->GetClass()->GetName() : TEXT("(raw)"), DstSize);
	return false;
}

bool FUAFRigVMComponent::CopyInputArgument(const UE::UAF::FFunctionArg& InputArg, const FProperty* ArgProperty, void* ArgMemory)
{
	if (InputArg.Struct != nullptr)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(ArgProperty);
		if (StructProperty == nullptr || StructProperty->Struct == nullptr || !InputArg.Struct->IsChildOf(StructProperty->Struct))
		{
			return false;
		}
		StructProperty->Struct->CopyScriptStruct(ArgMemory, InputArg.Memory);
		return true;
	}

	if (InputArg.Enum != nullptr)
	{
		// As with variables, an enum input only takes a value of its own enum.
		const FAnimNextParamType EnumType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, InputArg.Enum);
		return FAnimNextParamType::FromProperty(ArgProperty) == EnumType
			&& UE::StructUtils::SetPropertyValueFromInt64(ArgProperty, ArgMemory, *static_cast<const int32*>(InputArg.Memory));
	}

	return CopyArgumentCoerced(InputArg.Property, InputArg.Memory, InputArg.Size, ArgProperty, ArgMemory, ArgProperty ? ArgProperty->GetElementSize() : 0);
}

bool FUAFRigVMComponent::CopyOutputArgument(const UE::UAF::FFunctionArg& OutputArg, const FProperty* ArgProperty, const void* ArgMemory)
{
	if (OutputArg.Struct != nullptr)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(ArgProperty);
		if (StructProperty == nullptr || StructProperty->Struct == nullptr || !StructProperty->Struct->IsChildOf(OutputArg.Struct))
		{
			return false;
		}
		OutputArg.Struct->CopyScriptStruct(OutputArg.Memory, ArgMemory);
		return true;
	}
	return CopyArgumentCoerced(ArgProperty, ArgMemory, ArgProperty ? ArgProperty->GetElementSize() : 0, OutputArg.Property, OutputArg.Memory, OutputArg.Size);
}

bool FUAFRigVMComponent::FindCallTargets(const UObject* InOwnerAsset, UUAFRigVMAsset*& OutTargetAsset, FRigVMExtendedExecuteContext*& OutTargetContext)
{
	OutTargetAsset = nullptr;
	OutTargetContext = nullptr;

	FUAFAssetInstance& AssetInstance = GetAssetInstance();

	// Walk our host chain for the instance hosting the owner asset.
	FUAFAssetInstance* TargetInstance = &AssetInstance;
	if (InOwnerAsset)
	{
		while (TargetInstance && TargetInstance->GetAsset<UUAFRigVMAsset>() != InOwnerAsset)
		{
			TargetInstance = TargetInstance->GetHost();
		}
	}

	// An instance whose bind failed has no VM entry, and its context holds no runtime data to execute against.
	if (TargetInstance == &AssetInstance)
	{
		// Same instance: use this component's entry directly.
		OutTargetAsset = const_cast<UUAFRigVMAsset*>(AssetInstance.GetAsset<UUAFRigVMAsset>());
		if (InstanceAssetEntry.VM != nullptr)
		{
			OutTargetContext = &InstanceAssetEntry.ExtendedExecuteContext;
		}
	}
	else if (TargetInstance)
	{
		OutTargetAsset = const_cast<UUAFRigVMAsset*>(TargetInstance->GetAsset<UUAFRigVMAsset>());
		FUAFRigVMComponent* TargetComponent = TargetInstance->TryGetComponent<FUAFRigVMComponent>();
		if (TargetComponent != nullptr && TargetComponent->InstanceAssetEntry.VM != nullptr)
		{
			OutTargetContext = &TargetComponent->GetExtendedExecuteContext();
		}
	}
	else if (InOwnerAsset)
	{
		// Dispatch on the relevent UAF SharedVariable Asset if we can
		FUAFAssetInstance* OwningInstance = nullptr;
		for (FUAFAssetInstance* CurrentHostInstance = &AssetInstance; CurrentHostInstance != nullptr; CurrentHostInstance = CurrentHostInstance->GetHost())
		{
			if (CurrentHostInstance->Variables.AllSharedVariableContainersMap.Contains(InOwnerAsset))
			{
				OwningInstance = CurrentHostInstance;
				break;
			}
		}

		// If not, see if we can still call this based on variables available on root. Events may use this as they are declared on external UAF assets
		if (OwningInstance == nullptr)
		{
			OwningInstance = AssetInstance.GetRootInstance();
		}

		if (OwningInstance != nullptr)
		{
			FUAFRigVMComponent& OwningComponent = OwningInstance->GetOrAddComponent<FUAFRigVMComponent>();

			// Try to create RigVM call endpoint on resolved asset. Fails if VM variables needed are not a subset of asset variables available.
			if (FUAFRigVMEntry* Entry = OwningComponent.GetOrCreateReferencedAssetEntry(InOwnerAsset, AssetInstance))
			{
				OutTargetAsset = const_cast<UUAFRigVMAsset*>(Cast<UUAFRigVMAsset>(InOwnerAsset));
				OutTargetContext = &Entry->ExtendedExecuteContext;
			}
		}
	}

	return OutTargetAsset != nullptr && OutTargetContext != nullptr;
}

void FUAFRigVMComponent::PrepareTargetExecuteContextForCall(FRigVMExtendedExecuteContext& InTargetContext, TConstStructView<FUAFScriptContextData> InContextData)
{
	// Frame state lives on FUAFAssetContextData (delta + instance); the bare base context carries none.
	if (!InContextData.GetScriptStruct()->IsChildOf(FUAFAssetContextData::StaticStruct()))
	{
		return;
	}
	const FUAFAssetContextData& AssetContextData = InContextData.Get<FUAFAssetContextData>();

	FAnimNextExecuteContext& TargetUAFContext = InTargetContext.GetPublicDataSafe<FAnimNextExecuteContext>();
	TargetUAFContext.SetDeltaTime(AssetContextData.GetDeltaTime());
	if (FAnimNextModuleInstance* ModuleInstance = AssetContextData.GetInstance().GetRootInstance())
	{
		TargetUAFContext.SetOwningObject(ModuleInstance->GetObject());
		if (const FUAFMeshTransformComponent* MeshTransformComponent = ModuleInstance->TryGetComponent<FUAFMeshTransformComponent>())
		{
			TargetUAFContext.SetToWorldSpaceTransform(MeshTransformComponent->GetMeshTransform());
		}
#if UE_ENABLE_DEBUG_DRAWING
		TargetUAFContext.SetDrawInterface(ModuleInstance->GetDebugDrawInterface());
#endif
	}
}

const FAnimNextRigVMFunctionData* FUAFRigVMComponent::FindFunctionData(const UUAFRigVMAsset& Asset, const FAnimNextFunctionReference& Ref)
{
	const FGuid& Guid = Ref.GetFunctionGuid();
	if (Guid.IsValid())
	{
		for (const FAnimNextRigVMFunctionData& Function : Asset.FunctionData)
		{
			if (Function.FunctionGuid == Guid)
			{
				return &Function;
			}
		}
	}
#if WITH_EDITORONLY_DATA
	const FName EventName = Ref.GetEventName();
	if (!EventName.IsNone())
	{
		for (const FAnimNextRigVMFunctionData& Function : Asset.FunctionData)
		{
			if (Function.EventName == EventName)
			{
				return &Function;
			}
		}
	}
#endif
	return nullptr;
}

FUAFRigVMEntry* FUAFRigVMComponent::GetOrCreateReferencedAssetEntry(const UObject* InReferencedAsset, const FUAFAssetInstance& InCallingInstance)
{
	if (const int32* ExistingIdx = ReferencedAssetEntryIndexByAsset.Find(InReferencedAsset))
	{
		FUAFRigVMEntry* ExistingEntry = ReferencedAssetEntries[*ExistingIdx].Get();
		check(ExistingEntry && ExistingEntry->VM && ExistingEntry->ExtendedExecuteContext.VMHash == ExistingEntry->VM->GetVMHash());
		return ExistingEntry;
	}

	const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InReferencedAsset);
	if (Asset == nullptr || Asset->RigVM == nullptr)
	{
		return nullptr;
	}

	// Check the caller's host chain for a variable-container containing variable data for the provided asset. (see FUAFInstanceVariableData::AddVariablesContainerForAsset)
	auto FindContainerForSource = [&InCallingInstance](const UObject* Target) -> TSharedPtr<FUAFInstanceVariableContainer>
	{
		for (const FUAFAssetInstance* Current = &InCallingInstance; Current != nullptr; Current = Current->GetHost())
		{
			if (const int32* Idx = Current->Variables.AllSharedVariableContainersMap.Find(Target))
			{
				if (Current->Variables.AllSharedVariableContainers.IsValidIndex(*Idx))
				{
					if (TSharedPtr<FUAFInstanceVariableContainer> Pinned = Current->Variables.AllSharedVariableContainers[*Idx].Pin())
					{
						return Pinned;
					}
				}
			}
		}

		// Module-wide shared containers cover sources referenced by any instance in the
		// module; static visibility from the caller's own chain is not required
		if (FAnimNextModuleInstance* RootInstance = const_cast<FUAFAssetInstance&>(InCallingInstance).GetRootInstance())
		{
			return RootInstance->GetInternalVariableRegistry().FindContainer(Target);
		}
		return nullptr;
	};

	TArray<TSharedRef<FUAFInstanceVariableContainer>, TInlineAllocator<4>> AllContainers;
	int32 TotalNumVariables = 0;

	// Find variable container with variables for function-owning asset
	TSharedPtr<FUAFInstanceVariableContainer> SelfContainer = FindContainerForSource(Asset);
	if (SelfContainer.IsValid())
	{
		AllContainers.Add(SelfContainer.ToSharedRef());
		TotalNumVariables += SelfContainer->NumVariables;
	}
	else if (Asset->GetInternalVariableDefaults().GetNumPropertiesInBag() != 0)
	{
		UE_LOGF(LogAnimation, Warning,
			"Cross-VM dispatch into '%ls' rejected: no variable container for the target asset itself is reachable from caller '%ls'. "
			"Fix: the caller (or its module) must reference '%ls' as a shared-variable source.",
			*Asset->GetPathName(),
			*InCallingInstance.GetAssetName().ToString(),
			*Asset->GetFName().ToString());
		return nullptr;
	}

	// Find variable container with variables for each asset referenced _by the function-owning asset_ (required for, potential, cross asset variable references within function graph)
	bool bAllBundlesResolved = true;
	Asset->VisitReferencedVariableSources([&](const UObject* InReferencedVariableSource) -> bool
	{
		// A native Input struct has no container because its members live in the input variable context.
		// InitEntry binds those members to the input variable context.
		if (UE::UAF::IsNativeInputVariablesStruct(Cast<UScriptStruct>(InReferencedVariableSource)))
		{
			return true;
		}

		TSharedPtr<FUAFInstanceVariableContainer> RefContainer = FindContainerForSource(InReferencedVariableSource);
		if (!RefContainer.IsValid())
		{
			UE_LOGF(LogAnimation, Warning,
				"Cross-VM dispatch into '%ls' rejected: referenced bundle '%ls' has no container reachable from caller '%ls'. "
				"Fix: add '%ls' as a shared-variable reference somewhere in the chain.",
				*Asset->GetFName().ToString(),
				*InReferencedVariableSource->GetPathName(),
				*InCallingInstance.GetAssetName().ToString(),
				*InReferencedVariableSource->GetName());
			bAllBundlesResolved = false;
			return false;
		}
		AllContainers.Add(RefContainer.ToSharedRef());
		TotalNumVariables += RefContainer->NumVariables;
		return true;
	});

	if (!bAllBundlesResolved)
	{
		return nullptr;
	}

	// External defs beyond the container-backed count are Input-scope variables, bound to the
	// input context inside InitEntry rather than to a container.
	const int32 NumExternalVariables = Asset->RigVM->GetExternalVariableDefs().Num();
	if (TotalNumVariables > NumExternalVariables)
	{
		TStringBuilder<1024> Mismatch;
		Mismatch.Append(TEXT("\n    external variable defs: "));
		bool bFirst = true;
		for (const FRigVMExternalVariableDef& Def : Asset->RigVM->GetExternalVariableDefs())
		{
			Mismatch.Append(bFirst ? TEXT("") : TEXT(", "));
			Mismatch.Append(*Def.GetName().ToString());
			bFirst = false;
		}
		for (const TSharedRef<FUAFInstanceVariableContainer>& Container : AllContainers)
		{
			Mismatch.Appendf(TEXT("\n    container '%s': %d variables"), *Container->GetFName().ToString(), Container->NumVariables);
		}
		UE_LOGF(LogAnimation, Warning,
			"Cross-VM dispatch into '%ls' rejected: assembled container variable count (%d) exceeds asset's external variable count (%d). "
			"A container variable is not compiled into the target as an external (stale compile or scope mismatch):%ls",
			*Asset->GetPathName(), TotalNumVariables, NumExternalVariables, Mismatch.ToString());
		return nullptr;
	}

	TSharedPtr<UE::UAF::FUAFInputVariableContext> InputContext;
	if (FAnimNextModuleInstance* RootInstance = const_cast<FUAFAssetInstance&>(InCallingInstance).GetRootInstance())
	{
		InputContext = RootInstance->GetInputVariableContext();
	}

	TSharedPtr<FUAFRigVMEntry> NewEntry = MakeShared<FUAFRigVMEntry>();
	InitEntry(*NewEntry, Asset, MakeArrayView(AllContainers), TotalNumVariables, InputContext, InCallingInstance.Variables.OutputContext);
	if (!NewEntry->VM)
	{
		return nullptr;
	}

	FUAFRigVMEntry* RawPtr = NewEntry.Get();
	const int32 NewIndex = ReferencedAssetEntries.Add(MoveTemp(NewEntry));
	ReferencedAssetEntryIndexByAsset.Add(InReferencedAsset, NewIndex);
	return RawPtr;
}

void FUAFRigVMComponent::StaticCallEvent(TStructView<FUAFScriptComponent> InScriptComponent, TConstStructView<FUAFScriptContextData> InContextData)
{
	FUAFRigVMComponent& This = InScriptComponent.Get<FUAFRigVMComponent>();
#if DO_CHECK
	if (!ensure(This.bIsInitialized))
	{
		return;
	}
#endif

	const FName EventName = InContextData.Get<FUAFScriptContextData>().GetEventName();

	const UObject* OwnerAsset = nullptr;
	if (InContextData.GetScriptStruct()->IsChildOf(FUAFAssetContextData::StaticStruct()))
	{
		OwnerAsset = InContextData.Get<FUAFAssetContextData>().GetOwnerAsset();
	}

	// Resolve the target VM + context if needed, otherwise dispatch on this component's own entry.
	FRigVMExtendedExecuteContext* TargetContext = nullptr;
	URigVM* VM = nullptr;
	if (OwnerAsset != nullptr)
	{
		// Cross-VM: resolve the (possibly external/referenced) asset hosting the event.
		UUAFRigVMAsset* TargetAsset = nullptr;
		if (!This.FindCallTargets(OwnerAsset, TargetAsset, TargetContext))
		{
			UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::StaticCallEvent: failed to resolve target '%ls' for event '%ls' (see preceding cross-VM dispatch warnings for the reason).", *OwnerAsset->GetPathName(), *EventName.ToString());
			return;
		}

		if (TargetAsset)
		{
			VM = TargetAsset->RigVM.Get();
		}
	}
	else
	{
		// Local: this component's own VM entry.
		FUAFRigVMEntry& Entry = This.InstanceAssetEntry;
		TargetContext = &Entry.ExtendedExecuteContext;
		VM = Entry.VM;
	}

	if (VM == nullptr || !VM->ContainsEntry(EventName))
	{
		UE_LOGF(LogAnimation, Warning, "FUAFRigVMComponent::StaticCallEvent: VM of '%ls' does not contain event '%ls'.", OwnerAsset != nullptr ? *OwnerAsset->GetPathName() : TEXT("<local instance asset>"), *EventName.ToString());
		return;
	}
	check(TargetContext->VMHash == VM->GetVMHash());

	// Cross-VM: guard public data from before the context is prepared, so a re-entrant dispatch restores it for the outer call
	TOptional<TGuardValue<FRigVMExecuteContext>> PublicDataGuard;
	if (OwnerAsset != nullptr)
	{
		FRigVMExecuteContext& ContextPublicData = TargetContext->GetPublicData<>();
		PublicDataGuard.Emplace(ContextPublicData, ContextPublicData);
	}

	This.PrepareTargetExecuteContextForCall(*TargetContext, InContextData);

	FAnimNextExecuteContext& TargetUAFContext = TargetContext->GetPublicDataSafe<FAnimNextExecuteContext>();
	UE::UAF::FScopedExecuteContextData ContextDataScope(TargetUAFContext, InContextData);

	VM->ExecuteVM(*TargetContext, EventName);
}

TConstArrayView<UE::UAF::FScriptEventInfo> FUAFRigVMComponent::GetScriptEvents()
{
	if (ImplementedEvents.Num() > 0)
	{
		return ImplementedEvents;
	}

	FUAFAssetInstance& AssetInstance = GetAssetInstance();
	const UUAFRigVMAsset* Asset = AssetInstance.GetAsset<UUAFRigVMAsset>();
	// Only the entry's bind may set its VM, so a failed bind stays visible.
	URigVM* VM = Asset->RigVM;
	if (VM == nullptr)
	{
		return TConstArrayView<UE::UAF::FScriptEventInfo>();
	}

	// Get all the module events from the VM entry points, sorted by ordering in the frame
	ImplementedEvents.Reset();

	const FRigVMByteCode& ByteCode = VM->GetByteCode();
	const TArray<const FRigVMFunction*>& Functions = VM->GetFunctions();

	// The VM serializes its function names and bytecode, and derives the function table from them.
	// URigVM::PostLoad skips that derivation in the editor and leaves it to the asset recompile, and
	// nothing in our own init path derives it either: InitEntry calls URigVM::InitializeInstance, while
	// only URigVM::Initialize resolves functions. A nested synchronous package load can therefore reach
	// us before the recompile runs, leaving serialized bytecode entries with an empty function table.
	// Report no events rather than index the table with a bytecode CallableIndex it cannot answer; the
	// caching above re-runs this once the asset compiles.
	if (Functions.Num() != VM->GetFunctionNames().Num())
	{
		return TConstArrayView<UE::UAF::FScriptEventInfo>();
	}

	FRigVMInstructionArray Instructions = ByteCode.GetInstructions();
	for (int32 EntryIndex = 0; EntryIndex < ByteCode.NumEntries(); EntryIndex++)
	{
		const FRigVMByteCodeEntry& Entry = ByteCode.GetEntry(EntryIndex);
		// An event node with traits compiles to a SetupTraits immediately followed by its Execute
		int32 InstructionIndex = Entry.InstructionIndex;
		if (Instructions[InstructionIndex].OpCode == ERigVMOpCode::SetupTraits)
		{
			InstructionIndex++;
		}
		if (!Instructions.IsValidIndex(InstructionIndex) || Instructions[InstructionIndex].OpCode != ERigVMOpCode::Execute)
		{
			continue;
		}

		const FRigVMInstruction& Instruction = Instructions[InstructionIndex];
		const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
		const FRigVMFunction* Function = Functions[Op.CallableIndex];
		check(Function != nullptr);

		if (Function->Struct->IsChildOf(FRigUnit_AnimNextModuleEventBase::StaticStruct()))
		{
			TInstancedStruct<FRigUnit_AnimNextModuleEventBase> StructInstance;
			StructInstance.InitializeAsScriptStruct(Function->Struct);
			const FRigUnit_AnimNextModuleEventBase& Event = StructInstance.Get();
			UE::UAF::FScriptEventInfo& NewEvent = ImplementedEvents.AddDefaulted_GetRef();
			NewEvent.Struct = Function->Struct;
			NewEvent.Binding = Event.GetBindingFunction();
			NewEvent.Phase = Event.GetEventPhase();
			NewEvent.TickGroup = Event.GetTickGroup();
			NewEvent.EndTickGroup = Event.GetEndTickGroup();
			NewEvent.SortOrder = Event.GetSortOrder();
			NewEvent.bUserEvent = Event.IsUserEvent();
			NewEvent.bIsTask = Event.IsTask();
			NewEvent.bIsGameThreadTask = Event.IsGameThreadTask();

			FName EventName = Event.GetEventName();

			// User events can override their event name etc. via parameters
			if (Function->Struct->IsChildOf(FRigUnit_AnimNextUserEvent::StaticStruct()))
			{
				// Pull the values out of the literal memory
				FRigVMOperandArray Operands = ByteCode.GetOperandsForCallableOp(Instruction);
				check(Function->ArgumentNames.Num() == Operands.Num());
				int32 NumOperands = Operands.Num();
				for (int32 OperandIndex = 0; OperandIndex < NumOperands; ++OperandIndex)
				{
					const FRigVMOperand& Operand = Operands[OperandIndex];
					FName OperandName = Function->ArgumentNames[OperandIndex];
					if (OperandName == GET_MEMBER_NAME_CHECKED(FRigUnit_AnimNextUserEvent, Name))
					{
						check(Operand.GetMemoryType() == ERigVMMemoryType::Literal);
						EventName = *VM->LiteralMemoryStorage.GetData<FName>(Operand.GetRegisterIndex());
					}
					else if (OperandName == GET_MEMBER_NAME_CHECKED(FRigUnit_AnimNextUserEvent, SortOrder))
					{
						check(Operand.GetMemoryType() == ERigVMMemoryType::Literal);
						NewEvent.SortOrder = *VM->LiteralMemoryStorage.GetData<int32>(Operand.GetRegisterIndex());
					}
					else if (OperandName == GET_MEMBER_NAME_CHECKED(FRigUnit_AnimNextUserEvent, EndTickGroup))
					{
						check(Operand.GetMemoryType() == ERigVMMemoryType::Literal);
						NewEvent.EndTickGroup = *VM->LiteralMemoryStorage.GetData<
							TEnumAsByte<enum ETickingGroup>>(Operand.GetRegisterIndex());
					}
				}
			}

			NewEvent.Event = UE::UAF::FScriptEvent(&FUAFRigVMComponent::StaticCallEvent, EventName);
		}
	}

	Algo::Sort(ImplementedEvents, [](const UE::UAF::FScriptEventInfo& InA, const UE::UAF::FScriptEventInfo& InB)
	{
		if (InA.Phase != InB.Phase)
		{
			return InA.Phase < InB.Phase;
		}
		else if (InA.TickGroup != InB.TickGroup)
		{
			return InA.TickGroup < InB.TickGroup;
		}
		else if (InA.SortOrder != InB.SortOrder)
		{
			return InA.SortOrder < InB.SortOrder;
		}

		// Tie-break sorting on event name for determinism
		return InA.Event.GetEventName().Compare(InB.Event.GetEventName()) < 0;
	});

	return ImplementedEvents;
}

namespace UE::UAF::Private
{

// Whether the instructions an event runs, starting at its entry instruction, include a write of the system output
static bool EventWritesSystemOutput(const FRigVMByteCode& InByteCode, const FRigVMInstructionArray& InInstructions, const TArray<const FRigVMFunction*>& InFunctions, int32 InEntryInstructionIndex)
{
	// Last is INDEX_NONE for an entry, which runs until it exits
	struct FInstructionRange
	{
		int32 First = INDEX_NONE;
		int32 Last = INDEX_NONE;
	};

	TArray<FInstructionRange, TInlineAllocator<8>> PendingRanges;
	PendingRanges.Add({ InEntryInstructionIndex, INDEX_NONE });
	TSet<int32> VisitedRangeStarts;

	while (!PendingRanges.IsEmpty())
	{
		const FInstructionRange Range = PendingRanges.Pop();

		bool bAlreadyVisited = false;
		VisitedRangeStarts.Add(Range.First, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			continue;
		}

		for (int32 InstructionIndex = Range.First; InInstructions.IsValidIndex(InstructionIndex) && (Range.Last == INDEX_NONE || InstructionIndex <= Range.Last); ++InstructionIndex)
		{
			const FRigVMInstruction& Instruction = InInstructions[InstructionIndex];

			if (Instruction.OpCode == ERigVMOpCode::Execute)
			{
				const FRigVMExecuteOp& Op = InByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
				const FRigVMFunction* Function = InFunctions.IsValidIndex(Op.CallableIndex) ? InFunctions[Op.CallableIndex] : nullptr;
				if (Function != nullptr && Function->Struct != nullptr && Function->Struct->IsChildOf(FRigUnit_UAFWriteSystemOutput::StaticStruct()))
				{
					return true;
				}
			}
			else if (Instruction.OpCode == ERigVMOpCode::InvokeCallable)
			{
				const FRigVMInvokeCallableOp& Op = InByteCode.GetOpAt<FRigVMInvokeCallableOp>(Instruction);
				if (const FRigVMCallableInfo* Callable = InByteCode.GetCallable(Op.CallableIndex); Callable != nullptr && Callable->GetNumInstructions() > 0)
				{
					PendingRanges.Add({ Callable->FirstInstruction, Callable->LastInstruction });
				}
			}
			else if (Instruction.OpCode == ERigVMOpCode::InvokeEntry)
			{
				const FRigVMInvokeEntryOp& Op = InByteCode.GetOpAt<FRigVMInvokeEntryOp>(Instruction);
				const int32 EntryIndex = InByteCode.FindEntryIndex(Op.EntryName);
				if (EntryIndex != INDEX_NONE)
				{
					PendingRanges.Add({ InByteCode.GetEntry(EntryIndex).InstructionIndex, INDEX_NONE });
				}
			}
			else if (Instruction.OpCode == ERigVMOpCode::RunInstructions)
			{
				const FRigVMRunInstructionsOp& Op = InByteCode.GetOpAt<FRigVMRunInstructionsOp>(Instruction);
				if (Op.StartInstruction != INDEX_NONE && Op.EndInstruction != INDEX_NONE)
				{
					PendingRanges.Add({ Op.StartInstruction, Op.EndInstruction });
				}
			}
			else if (Instruction.OpCode == ERigVMOpCode::Exit && Range.Last == INDEX_NONE)
			{
				break;
			}
		}
	}

	return false;
}

}

TArray<ETickingGroup> FUAFRigVMComponent::GetSystemOutputTickGroups(const UUAFRigVMAsset& InAsset)
{
	TArray<ETickingGroup> TickGroups;

	const URigVM* VM = InAsset.GetRigVM();
	if (VM == nullptr)
	{
		return TickGroups;
	}

	// See GetScriptEvents: a VM loaded ahead of its asset's recompile has no function table to read yet
	const TArray<const FRigVMFunction*>& Functions = VM->GetFunctions();
	if (Functions.Num() != VM->GetFunctionNames().Num())
	{
		return TickGroups;
	}

	const FRigVMByteCode& ByteCode = VM->GetByteCode();
	const FRigVMInstructionArray Instructions = ByteCode.GetInstructions();

	for (int32 EntryIndex = 0; EntryIndex < ByteCode.NumEntries(); ++EntryIndex)
	{
		const FRigVMByteCodeEntry& Entry = ByteCode.GetEntry(EntryIndex);
		if (!Instructions.IsValidIndex(Entry.InstructionIndex))
		{
			continue;
		}

		const FRigVMInstruction& Instruction = Instructions[Entry.InstructionIndex];
		if (Instruction.OpCode != ERigVMOpCode::Execute)
		{
			continue;
		}

		const FRigVMExecuteOp& Op = ByteCode.GetOpAt<FRigVMExecuteOp>(Instruction);
		const FRigVMFunction* Function = Functions.IsValidIndex(Op.CallableIndex) ? Functions[Op.CallableIndex] : nullptr;
		if (Function == nullptr || Function->Struct == nullptr || !Function->Struct->IsChildOf(FRigUnit_AnimNextModuleEventBase::StaticStruct()))
		{
			continue;
		}

		if (UE::UAF::Private::EventWritesSystemOutput(ByteCode, Instructions, Functions, Entry.InstructionIndex))
		{
			TInstancedStruct<FRigUnit_AnimNextModuleEventBase> Event;
			Event.InitializeAsScriptStruct(Function->Struct);
			TickGroups.AddUnique(Event.Get().GetTickGroup());
		}
	}

	TickGroups.Sort();
	return TickGroups;
}
