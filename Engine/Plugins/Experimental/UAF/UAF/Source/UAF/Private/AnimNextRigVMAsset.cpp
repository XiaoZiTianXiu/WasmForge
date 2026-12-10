// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextRigVMAsset.h"

#if WITH_LIVE_CODING
#include "ILiveCodingModule.h"
#endif
#include "AnimNextRigVMFunctionData.h"
#include "RigVMRuntimeDataRegistry.h"
#include "Graph/RigUnit_AnimNextBeginExecution.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/ObjectSaveContext.h"

#if WITH_EDITOR
#include "IAnimNextUncookedOnlyModule.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#endif // WITH_EDITOR

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextRigVMAsset)

namespace UE::UAF::Private
{
#if WITH_EDITOR
	static UUAFRigVMAsset::FOnCompileJobEvent GOnCompileJobStarted;
	static UUAFRigVMAsset::FOnCompileJobEvent GOnCompileJobFinished;
#endif
}

UUAFRigVMAsset::UUAFRigVMAsset(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetRigVMExtendedExecuteContext(&ExtendedExecuteContext);
}

void UUAFRigVMAsset::BeginDestroy()
{
	Super::BeginDestroy();

	if (VM)
	{
		UE::UAF::FRigVMRuntimeDataRegistry::ReleaseAllVMRuntimeData(VM);
	}
}

void UUAFRigVMAsset::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	if (Ar.IsLoading())
	{
#if WITH_EDITORONLY_DATA
		if (EditorData)
		{
			// External editor-side APIs assume that the editordata is also loaded with the asset
			EditorData->ConditionalPreload();
		}
#endif

		ExtendedExecuteContext.InvalidateCachedMemory();

		VM = RigVM;
	}
}

int32 UUAFRigVMAsset::GetVariableIndexByName(FName InVariableName) const
{
	if (const int32* FoundIndex = VariableNameToIndex.Find(InVariableName))
	{
		return *FoundIndex;
	}
	return INDEX_NONE;
}

const FPropertyBagPropertyDesc* UUAFRigVMAsset::FindVariableDescByName(FName InVariableName) const
{
	// Input and Output variables compile into separate bags.
	if (const FPropertyBagPropertyDesc* Desc = VariableDefaults.FindPropertyDescByName(InVariableName))
	{
		return Desc;
	}
	if (const FPropertyBagPropertyDesc* Desc = InputVariableDefaults.FindPropertyDescByName(InVariableName))
	{
		return Desc;
	}
	return OutputVariableDefaults.FindPropertyDescByName(InVariableName);
}

void UUAFRigVMAsset::RebuildVariableNameIndex()
{
	VariableNameToIndex.Reset();
	if (const UPropertyBag* PropertyBagStruct = VariableDefaults.GetPropertyBagStruct())
	{
		TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBagStruct->GetPropertyDescs();
		VariableNameToIndex.Reserve(Descs.Num());
		for (int32 DescIndex = 0; DescIndex < Descs.Num(); ++DescIndex)
		{
			VariableNameToIndex.Add(Descs[DescIndex].Name, DescIndex);
		}
	}
}

EUAFVariableScope UUAFRigVMAsset::GetVariableScope(FName InVariableName) const
{
	if (const EUAFVariableScope* FoundScope = VariableScopes.Find(InVariableName))
	{
		return *FoundScope;
	}
	// Assets without scope data contain only Internal/Local variables; Internal matches
	// their public variables.
	return EUAFVariableScope::Internal;
}

void UUAFRigVMAsset::InitializeVariableScopesFromLegacyData()
{
	// Public -> Internal, Private -> Local; Input has no equivalent
	if (!VariableScopes.IsEmpty())
	{
		return;
	}

	if (const UPropertyBag* PropertyBagStruct = VariableDefaults.GetPropertyBagStruct())
	{
		for (const FPropertyBagPropertyDesc& Desc : PropertyBagStruct->GetPropertyDescs())
		{
			const bool bCrossAssetVisible = Desc.CachedProperty != nullptr && Desc.CachedProperty->HasAnyPropertyFlags(CPF_NativeAccessSpecifierPublic);
			VariableScopes.Add(Desc.Name, bCrossAssetVisible ? EUAFVariableScope::Internal : EUAFVariableScope::Local);
		}
	}
}

void UUAFRigVMAsset::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	// External editor-side APIs assume that the editordata is also postloaded with the asset
	EditorData->ConditionalPostLoad();
#endif

	InitializeVariableScopesFromLegacyData();

	RebuildVariableNameIndex();

	// In packaged builds, initialize the VM
	// In editor, the VM will be recompiled and initialized at UUAFRigVMAssetEditorData::HandlePackageDone::RecompileVM
#if !WITH_EDITOR
	if(VM != nullptr)
	{
		VM->ClearExternalVariables(ExtendedExecuteContext);
		VM->SetExternalVariableDefs(GetExternalVariablesImpl(false));
		VM->Initialize(ExtendedExecuteContext);
		InitializeVM(FRigUnit_AnimNextBeginExecution::EventName);
	}
#endif
}

void UUAFRigVMAsset::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

#if WITH_EDITORONLY_DATA
	if(EditorData)
	{
		EditorData->GetAssetRegistryTags(Context);
	}
#endif

#if WITH_EDITOR
	// Allow asset user data to output tags
	for(const UAssetUserData* AssetUserDataItem : *GetAssetUserDataArray())
	{
		if (AssetUserDataItem)
		{
			AssetUserDataItem->GetAssetRegistryTags(Context);
		}
	}
#endif // WITH_EDITOR
}

void UUAFRigVMAsset::PreDuplicate(FObjectDuplicationParameters& DupParams)
{
	Super::PreDuplicate(DupParams);

#if WITH_EDITORONLY_DATA
	if (EditorData)
	{
		EditorData->PreDuplicate(DupParams);
	}
#endif
}

void UUAFRigVMAsset::PostRename(UObject* OldOuter, const FName OldName)
{
	Super::PostRename(OldOuter, OldName);

#if WITH_EDITOR
	if (!EditorData || !OldOuter)
	{
		return;
	}

	IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
	if (!ClientHost)
	{
		return;
	}

	// On rename/move only remap stored paths; function identities are preserved.
	const FString OldAssetPath = FString::Printf(TEXT("%s.%s"), *OldOuter->GetPathName(), *OldName.ToString());
	const FString NewAssetPath = GetPathName();
	ClientHost->GetRigVMClient()->HandlePostRename(OldAssetPath, NewAssetPath, OldName.ToString(), GetFName().ToString());
#endif
}

TArray<FRigVMExternalVariable> UUAFRigVMAsset::GetExternalVariablesImpl(bool bFallbackToBlueprint) const
{
	TArray<FRigVMExternalVariable> ExternalVariables;
#if WITH_EDITOR
	UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule& UncookedModule = UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get();
	const bool bCompiledVariableDataOutOfDate = UncookedModule.DoesAssetVariablesRequireCompilation(this);
	if (bCompiledVariableDataOutOfDate && bFallbackToBlueprint)
	{
		// GetExternalVariablesForAsset returns the full live view, Input variables
		// included; do not also append the compiled input bag.
		UncookedModule.GetExternalVariablesForAsset(this, ExternalVariables);
		return ExternalVariables;
	}

	// Using of CombinedPropertyBag data is only valid if its up-to-date (or assumed up to date bFallbackToBlueprint = false)
	check(!bCompiledVariableDataOutOfDate || !bFallbackToBlueprint);

	if (CachedExternalVariables.IsSet())
	{
		return CachedExternalVariables.GetValue();
	}
#endif // WITH_EDITOR

	// RigVM external names must be unique, so the first bag to declare a name wins.
	auto AppendFromBag = [&ExternalVariables, this](const FInstancedPropertyBag& InPropertyBag)
	{
		const UPropertyBag* PropertyBag = InPropertyBag.GetPropertyBagStruct();
		if (PropertyBag == nullptr)
		{
			return;
		}

		TConstArrayView<FPropertyBagPropertyDesc> VariableDescs = PropertyBag->GetPropertyDescs();
		if (VariableDescs.Num() == 0)
		{
			return;
		}

		// The container is the bag's default memory. Instance init binds Input externals
		// to the input context's live storage.
		uint8* Container = const_cast<uint8*>(InPropertyBag.GetValue().GetMemory());
		ExternalVariables.Reserve(ExternalVariables.Num() + VariableDescs.Num());
		for (const FPropertyBagPropertyDesc& Desc : VariableDescs)
		{
			if (ExternalVariables.ContainsByPredicate([&Desc](const FRigVMExternalVariable& InExisting){ return InExisting.GetName() == Desc.Name; }))
			{
				continue;
			}

			const FProperty* Property = Desc.CachedProperty;
			FRigVMExternalVariable ExternalVariable = FRigVMExternalVariable::Make(Desc.ID, Property, Container);
			if (!ExternalVariable.IsValid())
			{
				UE_LOGF(LogRigVM, Error, "%ls: Property '%ls' of type '%ls' is not supported.", *GetName(), *Property->GetName(), *Property->GetCPPType());
				continue;
			}

			ExternalVariables.Add(ExternalVariable);
		}
	};

	AppendFromBag(CombinedPropertyBag);

	// The VM re-syncs its external defs from here on every Initialize. The runtime binding
	// walks the same bag order, so the appends and their order are a contract.
	AppendFromBag(InputVariableDefaults);
	AppendFromBag(ReferencedInputVariableDefaults);
	AppendFromBag(OutputVariableDefaults);
	AppendFromBag(ReferencedOutputVariableDefaults);

#if WITH_EDITOR
	CachedExternalVariables = ExternalVariables;
#endif

	return ExternalVariables;
}

#if WITH_EDITOR

UUAFRigVMAsset::FOnCompileJobEvent& UUAFRigVMAsset::OnCompileJobStarted()
{
	return UE::UAF::Private::GOnCompileJobStarted;
}

UUAFRigVMAsset::FOnCompileJobEvent& UUAFRigVMAsset::OnCompileJobFinished()
{
	return UE::UAF::Private::GOnCompileJobFinished;
}

#endif // WITH_EDITOR

void UUAFRigVMAsset::VisitReferencedVariableSources(TFunctionRef<bool(const UObject* InReferencedVariableSource)> VistorFunc) const
{
	bool bContinue = false;
	for (const UUAFRigVMAsset* ReferencedAsset : GetReferencedVariableAssets())
	{
		bContinue = VistorFunc(ReferencedAsset);
		if (!bContinue)
		{
			return;
		}
	}

	for (const UScriptStruct* Struct : GetReferencedVariableStructs())
	{
		bContinue = VistorFunc(Struct);
		if (!bContinue)
		{
			return;
		}
	}

	for (TScriptInterface<const IRigVMRuntimeAssetInterface> RigVMAsset : GetReferencedVariableRigVMAssets())
	{
		bContinue = VistorFunc(RigVMAsset.GetObject());
		if (!bContinue)
		{
			return;
		}
	}
}

