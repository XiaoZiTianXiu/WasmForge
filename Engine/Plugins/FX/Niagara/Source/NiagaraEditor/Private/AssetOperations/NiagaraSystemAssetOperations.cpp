// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetOperations/NiagaraSystemAssetOperations.h"

#include "Materials/MaterialInterface.h"
#include "Math/Vector.h"
#include "NiagaraCommon.h"
#include "NiagaraConstants.h"
#include "NiagaraDataInterface.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterEditorData.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraScriptMergeManager.h"
#include "NiagaraSystemEditorData.h"
#include "UObject/UObjectGlobals.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "NiagaraVariant.h"
#include "ScopedTransaction.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "Stateless/NiagaraStatelessEmitterTemplate.h"

#define LOCTEXT_NAMESPACE "NiagaraSystemAssetOperations"

namespace UE::Niagara::AssetOperations
{
namespace Private
{
	/** Without a template the emitter has no modules at all, and without a renderer it draws nothing. */
	void SetupStatelessEmitter(UNiagaraStatelessEmitter& StatelessEmitter, FName EmitterName)
	{
		StatelessEmitter.SetUniqueEmitterName(*EmitterName.ToString());
		StatelessEmitter.AddSpawnInfo();
		if (UClass* TemplateClass = FindObject<UClass>(nullptr, TEXT("/Script/Niagara.NiagaraStatelessEmitterDefault")))
		{
			StatelessEmitter.SetEmitterTemplate(Cast<UNiagaraStatelessEmitterTemplate>(TemplateClass->GetDefaultObject()));
		}

		FSoftObjectPath DefaultMaterial(TEXT("Material'/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial'"));
		UNiagaraSpriteRendererProperties* NewRenderer = NewObject<UNiagaraSpriteRendererProperties>(&StatelessEmitter, "Renderer", RF_Transactional);
		NewRenderer->Material = Cast<UMaterialInterface>(DefaultMaterial.TryLoad());
		StatelessEmitter.AddRenderer(NewRenderer, FGuid());
	}

	FNiagaraEmitterHandle* FindHandle(UNiagaraSystem& System, const FGuid& EmitterHandleId)
	{
		return System.GetEmitterHandles().FindByPredicate([&EmitterHandleId](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == EmitterHandleId; });
	}

	/**
	 * The name also becomes a UObject name under the system, where a stateless emitter or an orphan left by an earlier
	 * delete can still hold it, and AddEmitterHandle dereferences the duplicate without checking it. So the number has
	 * to clear objects as well as handle names, as AddEmitter does for the same reason.
	 */
	FName MakeUniqueHandleName(UNiagaraSystem& System, FName BaseName)
	{
		TSet<FName> ExistingNames;
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			ExistingNames.Add(Handle.GetName());
		}
		FName UniqueName = FNiagaraUtilities::GetUniqueName(MakeAllowedEmitterName(BaseName), ExistingNames);
		while (FindObjectFast<UObject>(&System, UniqueName))
		{
			UniqueName.SetNumber(UniqueName.GetNumber() + 1);
		}
		return UniqueName;
	}

} // namespace Private

/**
 * Posting the change alone is not enough: that only redraws, and a view model holds a raw handle pointer and an index
 * that the array invalidates as it grows.
 */
void FinishEmitterListChange(UNiagaraSystem& System)
{
	FNiagaraStackGraphUtilities::RebuildEmitterNodes(System);
	UNiagaraSystemEditorData* SystemEditorData = CastChecked<UNiagaraSystemEditorData>(System.GetEditorData(), ECastCheckedType::NullChecked);
	SystemEditorData->SynchronizeOverviewGraphWithSystem(System);
	OnEmitterListChanged().Broadcast(System);
}

FOnEmitterRenamed& OnEmitterRenamed()
{
	static FOnEmitterRenamed Delegate;
	return Delegate;
}

FOnEmitterEnabledChanged& OnEmitterEnabledChanged()
{
	static FOnEmitterEnabledChanged Delegate;
	return Delegate;
}

FOnEmitterListChanged& OnEmitterListChanged()
{
	static FOnEmitterListChanged Delegate;
	return Delegate;
}

FGuid AddEmitter(UNiagaraSystem& System, UNiagaraEmitter& Emitter, FGuid EmitterVersion, bool bCreateCopy, bool bShouldTransact)
{
	// Kill all system instances before modifying the emitter handle list to prevent accessing deleted data.
	FNiagaraEditorUtilities::KillSystemInstances(System);

	const FScopedTransaction AddTransaction(LOCTEXT("AddEmitter", "Add emitter"), bShouldTransact);
	System.Modify();

	TSet<FName> EmitterHandleNames;
	for (const FNiagaraEmitterHandle& EmitterHandle : System.GetEmitterHandles())
	{
		EmitterHandleNames.Add(EmitterHandle.GetName());
	}

	UNiagaraSystemEditorData* SystemEditorData = CastChecked<UNiagaraSystemEditorData>(System.GetEditorData(), ECastCheckedType::NullChecked);
	FNiagaraEmitterHandle EmitterHandle;
	if (SystemEditorData->GetOwningSystemIsPlaceholder() == false)
	{
		// FNiagaraUtilities::GetUniqueName will produce a unique emitter name (i.e. Empty -> Empty001 -> Empty002, etc)
		// but it will not produce a unique number so if that UObject is already taken by another object type we need to find a unique number
		// The number is not important to the stack / emitter name as it's not displayed but is important to avoid colliding between UNiagaraEmitter and UNiagaraStatelessEmitter types
		FName EmitterName = FNiagaraUtilities::GetUniqueName(MakeAllowedEmitterName(Emitter.GetFName()), EmitterHandleNames);
		while (FindObjectFast<UObject>(&System, EmitterName))
		{
			EmitterName.SetNumber(EmitterName.GetNumber() + 1);
		}

		EmitterHandle = System.AddEmitterHandle(Emitter, EmitterName, EmitterVersion);
	}
	else if (bCreateCopy)
	{
		// When editing an emitter asset we add the emitter as a duplicate so that the parent emitter is duplicated, but it's parent emitter
		// information is maintained.
		checkf(System.GetNumEmitters() == 0, TEXT("Can not add multiple emitters to a system being edited in emitter asset mode."));
		FNiagaraEmitterHandle TemporaryEmitterHandle(Emitter, EmitterVersion);
		EmitterHandle = System.DuplicateEmitterHandle(TemporaryEmitterHandle, *Emitter.GetUniqueEmitterName());
	}
	else
	{
		EmitterHandle = FNiagaraEmitterHandle(Emitter, EmitterVersion);
		System.AddEmitterHandleDirect(EmitterHandle);		
	}

	// We only want to use the default view state when actually adding an emitter to a system asset, not when opening up an emitter which adds said emitter to a transient system
	if (SystemEditorData->GetOwningSystemIsPlaceholder() == false)
	{
		FVersionedNiagaraEmitterData* EmitterData = EmitterHandle.GetEmitterData();
		UNiagaraEmitterEditorData* EmitterEditorData = EmitterData ? Cast<UNiagaraEmitterEditorData>(EmitterData->GetEditorData()) : nullptr;
		if (EmitterEditorData)
		{
			EmitterEditorData->SetShowSummaryView(Emitter.GetEmitterData(EmitterVersion)->AddEmitterDefaultViewState == ENiagaraEmitterDefaultSummaryState::Summary ? true : false);
		}
	}
	
	FinishEmitterListChange(System);

	return EmitterHandle.GetId();
}

void DeleteEmitters(UNiagaraSystem& System, const TSet<FGuid>& EmitterHandleIds, bool bShouldTransact)
{
	// Kill all system instances before modifying the emitter handle list to prevent accessing deleted data.
	FNiagaraEditorUtilities::KillSystemInstances(System);

	const FScopedTransaction DeleteTransaction(EmitterHandleIds.Num() == 1 ? LOCTEXT("DeleteEmitter", "Delete emitter") : LOCTEXT("DeleteEmitters", "Delete emitters"), bShouldTransact);

	System.Modify();
	System.RemoveEmitterHandlesById(EmitterHandleIds);

	FNiagaraScriptMergeManager::Get()->ClearMergeAdapterCache();
	FinishEmitterListChange(System);
}

bool ValidateEmitterName(FName Name, FText& OutError)
{
	const FString NameString = Name.ToString();
	if (Name.IsNone() || NameString.TrimStartAndEnd().IsEmpty())
	{
		OutError = LOCTEXT("EmitterNameEmpty", "Emitter names can't be empty.");
		return false;
	}

	static const FName ReservedNamespaces[] =
	{
		FNiagaraConstants::ArrayNamespace,
		FName(PARAM_MAP_RAPID_ITERATION_BASE_STR),
		FNiagaraConstants::DataInstanceNamespace,
		FNiagaraConstants::EmitterNamespace,
		FNiagaraConstants::EngineNamespace,
		FNiagaraConstants::InitialNamespace,
		FNiagaraConstants::LocalNamespace,
		FNiagaraConstants::ModuleNamespace,
		FNiagaraConstants::OutputNamespace,
		FNiagaraConstants::OwnerNamespace,
		FNiagaraConstants::ParameterCollectionNamespace,
		FNiagaraConstants::ParticleAttributeNamespace,
		FNiagaraConstants::PreviousNamespace,
		FNiagaraConstants::SharedNamespace,
		FNiagaraConstants::StackContextNamespace,
		FNiagaraConstants::StaticSwitchNamespace,
		FNiagaraConstants::SystemNamespace,
		FNiagaraConstants::TransientNamespace,
		FNiagaraConstants::UserNamespace
	};
	// The handle stores the sanitized name, so check that form too.
	const FName SanitizedName(*FNiagaraUtilities::SanitizeNameForObjectsAndPackages(NameString));
	for (const FName ReservedNamespace : ReservedNamespaces)
	{
		if (Name == ReservedNamespace || SanitizedName == ReservedNamespace)
		{
			OutError = FText::Format(LOCTEXT("EmitterNameReserved", "\"{0}\" is a reserved parameter namespace; an emitter's own parameters are named after the emitter, so it can't use this name."), FText::FromName(Name));
			return false;
		}
	}

	OutError = FText::GetEmpty();
	return true;
}

bool ValidateEmitterNameString(const FString& Name, FText& OutError)
{
	if (Name.Len() >= NAME_SIZE)
	{
		OutError = FText::Format(LOCTEXT("EmitterNameTooLong", "Emitter names must be shorter than {0} characters."), FText::AsNumber(NAME_SIZE));
		return false;
	}
	return ValidateEmitterName(FName(*Name), OutError);
}

FName MakeAllowedEmitterName(FName BaseName)
{
	FText Unused;
	if (ValidateEmitterName(BaseName, Unused))
	{
		return BaseName;
	}
	const FString BaseString = BaseName.IsNone() ? FString() : BaseName.ToString().TrimStartAndEnd();
	const FString Suffix(TEXT("_Emitter"));
	return BaseString.IsEmpty() ? FName(TEXT("NewEmitter")) : FName(*(BaseString.Left(NAME_SIZE - 1 - Suffix.Len()) + Suffix));
}

bool SetEmitterEnabled(UNiagaraSystem& System, const FGuid& EmitterHandleId, bool bEnabled, bool bRequestRecompile, bool bShouldTransact)
{
	for (FNiagaraEmitterHandle& EmitterHandle : System.GetEmitterHandles())
	{
		if (EmitterHandle.GetId() == EmitterHandleId)
		{
			if (EmitterHandle.GetIsEnabled() == bEnabled)
			{
				return false;
			}
			FScopedTransaction ScopedTransaction(LOCTEXT("SetEmitterEnabled", "Change emitter enabled state"), bShouldTransact);
			System.Modify();
			EmitterHandle.SetIsEnabled(bEnabled, System, bRequestRecompile);
			OnEmitterEnabledChanged().Broadcast(System, EmitterHandleId);
			return true;
		}
	}
	return false;
}

bool RenameEmitter(UNiagaraSystem& System, const FGuid& EmitterHandleId, FName NewName, bool bShouldTransact)
{
	FText NameError;
	if (!ValidateEmitterName(NewName, NameError))
	{
		return false;
	}

	for (FNiagaraEmitterHandle& EmitterHandle : System.GetEmitterHandles())
	{
		if (EmitterHandle.GetId() == EmitterHandleId)
		{
			if (EmitterHandle.GetName().IsEqual(NewName, ENameCase::CaseSensitive, false))
			{
				return false;
			}
			FScopedTransaction ScopedTransaction(LOCTEXT("RenameEmitter", "Edit emitter name"), bShouldTransact);
			System.Modify();
			EmitterHandle.SetName(NewName, System);
			OnEmitterRenamed().Broadcast(System, EmitterHandleId);
			return true;
		}
	}
	return false;
}

FGuid AddStatelessEmitter(UNiagaraSystem& System, FName RequestedName, bool bShouldTransact)
{
	FText NameError;
	if (!RequestedName.IsNone() && !ValidateEmitterName(RequestedName, NameError))
	{
		return FGuid();
	}

	// Kill all system instances before modifying the emitter handle list to prevent accessing deleted data.
	FNiagaraEditorUtilities::KillSystemInstances(System);

	const FName UniqueName = Private::MakeUniqueHandleName(System, RequestedName.IsNone() ? FName("Lightweight") : RequestedName);
	const FScopedTransaction AddTransaction(LOCTEXT("AddLightweightEmitter", "Add lightweight emitter"), bShouldTransact);
	System.Modify();

	// The handle keeps an empty standard emitter alongside the stateless one, as the System Overview's add does.
	UNiagaraEmitter* EmptyEmitter = NewObject<UNiagaraEmitter>(GetTransientPackage());
	UNiagaraEmitterFactoryNew::InitializeEmitter(EmptyEmitter, false);
	EmptyEmitter->SetUniqueEmitterName(UniqueName.ToString());
	EmptyEmitter->SetFlags(RF_Transactional);
	EmptyEmitter->bIsInheritable = false;

	const FGuid AddedEmitterHandleId = System.AddEmitterHandle(*EmptyEmitter, UniqueName, FGuid()).GetId();
	FNiagaraEmitterHandle* AddedHandle = Private::FindHandle(System, AddedEmitterHandleId);
	if (AddedHandle == nullptr)
	{
		return FGuid();
	}

	const FName StatelessObjectName = MakeUniqueObjectName(&System, UNiagaraStatelessEmitter::StaticClass(), *UniqueName.ToString());
	UNiagaraStatelessEmitter* StatelessEmitter = NewObject<UNiagaraStatelessEmitter>(&System, StatelessObjectName, RF_Transactional);
	Private::SetupStatelessEmitter(*StatelessEmitter, UniqueName);
	AddedHandle->SetStatelessEmitter(StatelessEmitter);
	AddedHandle->SetEmitterMode(System, ENiagaraEmitterMode::Stateless);

	FinishEmitterListChange(System);
	return AddedEmitterHandleId;
}

FGuid CopyEmitterHandle(UNiagaraSystem& SourceSystem, const FGuid& SourceEmitterHandleId, UNiagaraSystem& TargetSystem, FName RequestedName, bool bShouldTransact, bool bFinishListChange)
{
	const FNiagaraEmitterHandle* FoundHandle = Private::FindHandle(SourceSystem, SourceEmitterHandleId);
	FText NameError;
	if (FoundHandle == nullptr || (!RequestedName.IsNone() && !ValidateEmitterName(RequestedName, NameError)))
	{
		return FGuid();
	}
	// Copied because duplicating appends to the handle array, which reallocates under a reference into it.
	const FNiagaraEmitterHandle HandleToDuplicate = *FoundHandle;

	FNiagaraEditorUtilities::KillSystemInstances(TargetSystem);
	const FName UniqueName = Private::MakeUniqueHandleName(TargetSystem, RequestedName.IsNone() ? HandleToDuplicate.GetName() : RequestedName);
	const FScopedTransaction CopyTransaction(LOCTEXT("CopyEmitterHandle", "Copy emitter handle"), bShouldTransact);
	TargetSystem.Modify();
	const FGuid NewEmitterHandleId = TargetSystem.DuplicateEmitterHandle(HandleToDuplicate, UniqueName).GetId();

	if (bFinishListChange)
	{
		FinishEmitterListChange(TargetSystem);
	}
	return Private::FindHandle(TargetSystem, NewEmitterHandleId) ? NewEmitterHandleId : FGuid();
}

void AddUserParameter(UNiagaraSystem& System, const FNiagaraVariableBase& UserParameter, bool bShouldTransact)
{
	const FScopedTransaction Transaction(LOCTEXT("AddUserParameter", "Add user parameter"), bShouldTransact);
	System.Modify();
	System.GetExposedParameters().AddParameter(UserParameter);
}

bool SetUserParameterDefaultValue(UNiagaraSystem& System, const FNiagaraVariableBase& UserParameter, const FNiagaraVariant& DefaultValue, bool bShouldTransact)
{
	int32 ParameterOffset = System.GetExposedParameters().IndexOf(UserParameter);
	if (ParameterOffset == INDEX_NONE)
	{
		return false;
	}

	const FNiagaraTypeDefinition& ParameterType = UserParameter.GetType();
	if (ParameterType.IsDataInterface()
		&& (DefaultValue.GetDataInterface() == nullptr || DefaultValue.GetDataInterface()->GetClass() != ParameterType.GetClass()))
	{
		return false;
	}
	if (ParameterType.GetStruct() != nullptr && DefaultValue.GetNumBytes() != ParameterType.GetSize())
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetUserParameterDefaultValue", "Set user parameter default"), bShouldTransact);
	System.Modify();
	if (ParameterType.IsDataInterface())
	{
		UNiagaraDataInterface* DataInterface = System.GetExposedParameters().GetDataInterface(ParameterOffset);
		DataInterface->Modify();
		DefaultValue.GetDataInterface()->CopyTo(DataInterface);
	}
	else if (ParameterType.IsUObject())
	{
		System.GetExposedParameters().SetUObject(DefaultValue.GetUObject(), ParameterOffset);
	}
	else
	{
		if (UserParameter.GetType() == FNiagaraTypeDefinition::GetPositionDef() && DefaultValue.GetNumBytes() == sizeof(FVector))
		{
			const FVector* PositionVector = reinterpret_cast<const FVector*>(DefaultValue.GetBytes());
			System.GetExposedParameters().SetPositionParameterValue(*PositionVector, UserParameter.GetName());
		}
		else
		{
			System.GetExposedParameters().SetParameterData(DefaultValue.GetBytes(), ParameterOffset, DefaultValue.GetNumBytes());
		}
	}
	return true;
}

} // namespace UE::Niagara::AssetOperations

#undef LOCTEXT_NAMESPACE
