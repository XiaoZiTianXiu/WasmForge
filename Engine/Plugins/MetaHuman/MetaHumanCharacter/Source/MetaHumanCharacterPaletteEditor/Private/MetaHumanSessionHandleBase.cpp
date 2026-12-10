// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanSessionHandleBase.h"

#include "MetaHumanCollection.h"
#include "MetaHumanCollectionEditingSession.h"
#include "MetaHumanCollectionSessionHandle.h"
#include "MetaHumanEditingSessionUtils.h"
#include "MetaHumanInstance.h"
#include "MetaHumanInstanceEditingSession.h"
#include "Editor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ScopedTransaction.h"
#include "UObject/Stack.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

using UE::MetaHuman::Private::FindDeclaredInstanceParameters;

void UMetaHumanSessionHandleBase::Close()
{
	if (!bOpen)
	{
		return;
	}
	UMetaHumanEditingSessionBase* ClosedSession = Session;
	CloseWithReason(LOCTEXT("ClosedByClientReason", "it was closed by its client"));
	if (ClosedSession)
	{
		ClosedSession->ReleaseIfUnused();
	}
}

void UMetaHumanSessionHandleBase::CloseWithReason(const FText& Reason)
{
	bOpen = false;
	ClosedReason = Reason;
	Session = nullptr;
}

FString UMetaHumanSessionHandleBase::GetClientKey() const
{
	return ClientKind == EMetaHumanSessionClientKind::Interactive ? UMetaHumanEditingSessionBase::UserClientKey : ClientLabel;
}

UMetaHumanEditingSessionBase* UMetaHumanSessionHandleBase::GetSessionBase() const
{
	return bOpen ? Session.Get() : nullptr;
}

bool UMetaHumanSessionHandleBase::CheckOpen(const TCHAR* Operation) const
{
	if (!bOpen || !Session || !Session->IsActive())
	{
		const FText Reason = ClosedReason.IsEmpty() ? LOCTEXT("SessionInactiveReason", "the session was released") : ClosedReason;
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%s: this session handle is closed because %s. Call the subsystem's open_collection_session or open_instance_session again and fetch staged objects from the new handle."),
			Operation, *Reason.ToString()));
		return false;
	}

	if (ClientKind == EMetaHumanSessionClientKind::Script && !Session->UnreportedExternalWrites.IsEmpty())
	{
		// A warning rather than an error: the write already happened, and this call is unrelated to it.
		const FString Message = FString::Printf(TEXT("Staged objects were changed outside any session handle since the last call:\n%s"),
			*FString::Join(Session->UnreportedExternalWrites, TEXT("\n")));
		Session->UnreportedExternalWrites.Reset();
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
	}
	return true;
}

bool UMetaHumanSessionHandleBase::BeginEdit(const TCHAR* Operation)
{
	if (!CheckOpen(Operation))
	{
		return false;
	}
	Session->NoteHandleCall(this);
	return true;
}

bool UMetaHumanSessionHandleBase::BeginTransactedEdit(const TCHAR* Operation, TOptional<FScopedTransaction>& OutTransaction)
{
	if (!BeginEdit(Operation))
	{
		return false;
	}
	if (GEditor && !GIsTransacting && !GEditor->IsTransactionActive())
	{
		OutTransaction.Emplace(FText::Format(LOCTEXT("HandleEditTransaction", "{0}: {1}"),
			FText::FromString(ClientLabel), FText::FromString(FName::NameToDisplayString(Operation, false))));
	}
	return true;
}

TValueOrError<void, FText> UMetaHumanSessionHandleBase::CheckOtherClientsChanges(bool bIncludeOtherClientsChanges, const FText& Operation) const
{
	return Session->CheckOtherClientsChanges(*this, bIncludeOtherClientsChanges, Operation);
}

UMetaHumanInstance* UMetaHumanSessionHandleBase::GetStagedInstance() const
{
	return CheckOpen(TEXT("GetStagedInstance")) ? Session->GetStagedInstance() : nullptr;
}

bool UMetaHumanSessionHandleBase::SetSlotSelection(const FMetaHumanPipelineSlotSelection& Selection)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("SetSlotSelection"), Transaction) && Session->SetSlotSelection(Selection);
}

bool UMetaHumanSessionHandleBase::AddSlotSelection(const FMetaHumanPipelineSlotSelection& Selection)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("AddSlotSelection"), Transaction) && Session->AddSlotSelection(Selection);
}

bool UMetaHumanSessionHandleBase::RemoveSlotSelection(const FMetaHumanPipelineSlotSelection& Selection)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("RemoveSlotSelection"), Transaction) && Session->RemoveSlotSelection(Selection);
}

bool UMetaHumanSessionHandleBase::SetInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("SetInstanceParameterOverrides"), Transaction) && Session->SetInstanceParameterOverrides(ItemPath, Values);
}

bool UMetaHumanSessionHandleBase::ClearInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("ClearInstanceParameterOverrides"), Transaction) && Session->ClearInstanceParameterOverrides(ItemPath);
}

bool UMetaHumanSessionHandleBase::ClearAllInstanceParameterOverrides()
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("ClearAllInstanceParameterOverrides"), Transaction) && Session->ClearAllInstanceParameterOverrides();
}

TArray<FMetaHumanCharacterInstanceParameter> UMetaHumanSessionHandleBase::GetInstanceParameters(const FMetaHumanPaletteItemPath& ItemPath)
{
	if (!CheckOpen(TEXT("GetInstanceParameters")))
	{
		return {};
	}

	// Parameters are declared by the Collection's built data, so no assembly is needed
	const UMetaHumanCollection* StagedInstanceCollection = Session->GetStagedInstance()->GetMetaHumanCollection();
	if (!StagedInstanceCollection || !StagedInstanceCollection->IsBuilt())
	{
		const FString Advice = IsA<UMetaHumanCollectionSessionHandle>()
			? TEXT("Call get_committed_instance_parameters for the parameters the committed build declares, which are expected but not guaranteed to match, or build_preview to build the staged Collection.")
			: TEXT("Apply the Collection to build it.");
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetInstanceParameters: the staged Instance's Collection '%s' isn't built, so its parameters are unknown. %s"),
			*GetPathNameSafe(StagedInstanceCollection), *Advice));
		return {};
	}

	const FInstancedPropertyBag* DeclaredParameters = FindDeclaredInstanceParameters(StagedInstanceCollection, ItemPath);
	return MakeBoundInstanceParameters(ItemPath, DeclaredParameters ? *DeclaredParameters : FInstancedPropertyBag());
}

TArray<FMetaHumanCharacterInstanceParameter> UMetaHumanSessionHandleBase::MakeBoundInstanceParameters(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Parameters)
{
	TArray<FMetaHumanCharacterInstanceParameter> BoundParameters = UMetaHumanCharacterInstanceBlueprintLibrary::MakeInstanceParameters(Session->GetStagedInstance(), ItemPath, Parameters);
	for (FMetaHumanCharacterInstanceParameter& Parameter : BoundParameters)
	{
		Parameter.EditRoute = this;
	}
	return BoundParameters;
}

bool UMetaHumanSessionHandleBase::SetInstanceParameterValues(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values)
{
	if (!SetInstanceParameterOverrides(ItemPath, Values))
	{
		return false;
	}
	// A synchronous change subscriber may have resolved the session and closed this handle.
	if (Session)
	{
		WarnAboutUndeclaredParameters(ItemPath, Values);
	}
	return true;
}

void UMetaHumanSessionHandleBase::WarnAboutUndeclaredParameters(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values) const
{
	const UMetaHumanCollection* StagedInstanceCollection = Session->GetStagedInstance()->GetMetaHumanCollection();
	const UMetaHumanCollection* CheckedCollection = nullptr;
	const TCHAR* CheckedBuild = nullptr;
	if (StagedInstanceCollection && StagedInstanceCollection->IsBuilt())
	{
		CheckedCollection = StagedInstanceCollection;
		CheckedBuild = TEXT("the staged build");
	}
	else if (const UMetaHumanCollection* CommittedCollection = GetCommittedCollectionForParameters(); CommittedCollection && CommittedCollection->IsBuilt())
	{
		CheckedCollection = CommittedCollection;
		CheckedBuild = TEXT("the committed build (the staged Collection isn't built, so they can't be checked against it)");
	}
	if (!CheckedCollection)
	{
		// Nothing to check against. The pipeline filters undeclared overrides at assembly.
		return;
	}

	const FInstancedPropertyBag* DeclaredParameters = FindDeclaredInstanceParameters(CheckedCollection, ItemPath);
	TArray<FString> UndeclaredNames;
	if (const UPropertyBag* ValuesStruct = Values.GetPropertyBagStruct())
	{
		for (const FPropertyBagPropertyDesc& Desc : ValuesStruct->GetPropertyDescs())
		{
			const FPropertyBagPropertyDesc* DeclaredDesc = DeclaredParameters ? DeclaredParameters->FindPropertyDescByName(Desc.Name) : nullptr;
			if (!DeclaredDesc || !DeclaredDesc->CompatibleType(Desc))
			{
				UndeclaredNames.Add(FString::Printf(TEXT("'%s'"), *Desc.Name.ToString()));
			}
		}
	}
	if (UndeclaredNames.IsEmpty())
	{
		return;
	}

	const FString Message = FString::Printf(
		TEXT("Parameter %s isn't declared with that type for item '%s' by %s. The override is stored but ignored unless the pipeline declares it; clear_instance_parameter_overrides removes it."),
		*FString::Join(UndeclaredNames, TEXT(", ")), *ItemPath.ToDebugString(), CheckedBuild);
	FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
}

bool UMetaHumanSessionHandleBase::GetInstanceParameterValues(const FMetaHumanPaletteItemPath& ItemPath, FName ParameterName, FInstancedPropertyBag& OutValues)
{
	if (!CheckOpen(TEXT("GetInstanceParameterValue")))
	{
		return false;
	}

	const UMetaHumanInstance* StagedInstance = Session->GetStagedInstance();
	FInstancedPropertyBag Overrides = StagedInstance->GetInstanceParameterOverrides(ItemPath);
	const UMetaHumanCollection* StagedInstanceCollection = StagedInstance->GetMetaHumanCollection();
	if (StagedInstanceCollection && StagedInstanceCollection->IsBuilt())
	{
		const FInstancedPropertyBag* DeclaredParameters = FindDeclaredInstanceParameters(StagedInstanceCollection, ItemPath);
		if (DeclaredParameters && DeclaredParameters->FindPropertyDescByName(ParameterName))
		{
			OutValues = *DeclaredParameters;
			OutValues.CopyMatchingValuesByName(Overrides);
			return true;
		}
	}

	if (Overrides.FindPropertyDescByName(ParameterName))
	{
		OutValues = MoveTemp(Overrides);
		return true;
	}

	if (!StagedInstanceCollection || !StagedInstanceCollection->IsBuilt())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("The staged value of parameter '%s' is unknown: it has no staged override and the staged Instance's Collection isn't built. ")
			TEXT("Build it (build_preview on a Collection handle), or read the committed value from the committed Collection's default Instance."),
			*ParameterName.ToString()));
		return false;
	}

	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Parameter '%s' isn't declared for item '%s' by the staged build and has no staged override."),
		*ParameterName.ToString(), *ItemPath.ToDebugString()));
	return false;
}

void UMetaHumanSessionHandleBase::NotifyStagedInstanceModified()
{
	if (!BeginEdit(TEXT("NotifyStagedInstanceModified")))
	{
		return;
	}
	if (UMetaHumanCollectionEditingSession* CollectionSession = Cast<UMetaHumanCollectionEditingSession>(Session))
	{
		CollectionSession->NotifyStagedInstanceModified();
	}
	else
	{
		CastChecked<UMetaHumanInstanceEditingSession>(Session)->NotifyStagedInstanceModified();
	}
}

bool UMetaHumanSessionHandleBase::HasUnappliedEdits() const
{
	return CheckOpen(TEXT("HasUnappliedEdits")) && Session->HasAnyUnappliedEdits();
}

bool UMetaHumanSessionHandleBase::HasUndoConflict() const
{
	if (!CheckOpen(TEXT("HasUndoConflict")))
	{
		return false;
	}
	if (const UMetaHumanCollectionEditingSession* CollectionSession = Cast<UMetaHumanCollectionEditingSession>(Session))
	{
		return CollectionSession->HasUndoConflict();
	}
	return CastChecked<UMetaHumanInstanceEditingSession>(Session)->HasUndoConflict();
}

int32 UMetaHumanSessionHandleBase::GetChangeCount() const
{
	return CheckOpen(TEXT("GetChangeCount")) ? Session->GetChangeCount(GetClientKey()) : 0;
}

#undef LOCTEXT_NAMESPACE
