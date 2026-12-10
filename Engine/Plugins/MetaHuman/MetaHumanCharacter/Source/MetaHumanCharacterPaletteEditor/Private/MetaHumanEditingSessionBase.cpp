// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanEditingSessionBase.h"

#include "MetaHumanCharacterPaletteEditorLog.h"
#include "MetaHumanCharacterPipelineSpecification.h"
#include "MetaHumanCollection.h"
#include "MetaHumanCollectionEditingSubsystem.h"
#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanEditingSessionUtils.h"
#include "MetaHumanInstance.h"
#include "MetaHumanSessionHandleBase.h"
#include "Editor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Logging/StructuredLog.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

using UE::MetaHuman::Private::DescribeSlotSelection;

namespace
{
void RaiseSessionScriptError(const TCHAR* Operation, const TCHAR* Message)
{
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), Operation, Message));
}

FString DescribeInstanceParameters(const FMetaHumanPaletteItemPath& ItemPath)
{
	return FString::Printf(TEXT("Parameters %s"), *ItemPath.ToDebugString());
}
}

const FString UMetaHumanEditingSessionBase::UserClientKey(TEXT("<User>"));
const FString UMetaHumanEditingSessionBase::ExternalClientKey(TEXT("<External>"));

TArray<UMetaHumanSessionHandleBase*> UMetaHumanEditingSessionBase::GetOpenHandles() const
{
	TArray<UMetaHumanSessionHandleBase*> OpenHandles;
	for (UMetaHumanSessionHandleBase* Handle : Handles)
	{
		if (Handle && Handle->IsOpen())
		{
			OpenHandles.Add(Handle);
		}
	}
	return OpenHandles;
}

bool UMetaHumanEditingSessionBase::HasOpenInteractiveHandle() const
{
	return GetOpenHandles().ContainsByPredicate([](const UMetaHumanSessionHandleBase* Handle)
	{
		return Handle->GetClientKind() == EMetaHumanSessionClientKind::Interactive;
	});
}

TArray<FString> UMetaHumanEditingSessionBase::GetActiveScriptClientsWithChanges() const
{
	TArray<FString> Labels;
	for (const UMetaHumanSessionHandleBase* Handle : GetOpenHandles())
	{
		if (Handle->GetClientKind() == EMetaHumanSessionClientKind::Script && GetChangeCount(Handle->GetClientKey()) > 0)
		{
			Labels.AddUnique(Handle->GetClientLabel());
		}
	}
	return Labels;
}

TArray<FString> UMetaHumanEditingSessionBase::GetDepartedScriptClientsWithChanges() const
{
	const TArray<FString> ActiveLabels = GetActiveScriptClientsWithChanges();
	TArray<FString> Labels;
	for (const TPair<FString, FMetaHumanSessionClientChanges>& Pair : GetChangesByClient())
	{
		if (Pair.Key != UserClientKey && Pair.Key != ExternalClientKey && !Pair.Value.Changes.IsEmpty() && !ActiveLabels.Contains(Pair.Key))
		{
			Labels.Add(Pair.Key);
		}
	}
	return Labels;
}

int32 UMetaHumanEditingSessionBase::GetChangeCount(const FString& ClientKey) const
{
	const FMetaHumanSessionClientChanges* Changes = GetChangesByClient().Find(ClientKey);
	return Changes ? Changes->Changes.Num() : 0;
}

void UMetaHumanEditingSessionBase::CloseScriptHandles(const FText& Reason)
{
	for (UMetaHumanSessionHandleBase* Handle : GetOpenHandles())
	{
		if (Handle->GetClientKind() == EMetaHumanSessionClientKind::Script)
		{
			Handle->CloseWithReason(Reason);
		}
	}
	ReleaseIfUnused();
}

void UMetaHumanEditingSessionBase::CloseIdleScriptHandles(const FText& Reason)
{
	for (UMetaHumanSessionHandleBase* Handle : GetOpenHandles())
	{
		if (Handle->GetClientKind() == EMetaHumanSessionClientKind::Script && GetChangeCount(Handle->GetClientKey()) == 0)
		{
			Handle->CloseWithReason(Reason);
		}
	}
	ReleaseIfUnused();
}

void UMetaHumanEditingSessionBase::CloseAllHandles(const FText& Reason)
{
	for (UMetaHumanSessionHandleBase* Handle : GetOpenHandles())
	{
		Handle->CloseWithReason(Reason);
	}
}

UMetaHumanSessionHandleBase* UMetaHumanEditingSessionBase::GetHandleUsedThisFrame() const
{
	UMetaHumanSessionHandleBase* Handle = LastCallingHandle.Get();
	return Handle && Handle->IsOpen() && LastHandleCallFrame == GFrameCounter ? Handle : nullptr;
}

FString UMetaHumanEditingSessionBase::ResolveWritingClientKey() const
{
	if (const UMetaHumanSessionHandleBase* Handle = GetHandleUsedThisFrame())
	{
		return Handle->GetClientKey();
	}
	return HasOpenInteractiveHandle() ? UserClientKey : ExternalClientKey;
}

void UMetaHumanEditingSessionBase::NoteHandleCall(UMetaHumanSessionHandleBase* Handle)
{
	LastCallingHandle = Handle;
	LastHandleCallFrame = GFrameCounter;
}

void UMetaHumanEditingSessionBase::AttributeChange(const FString& Thing)
{
	// Undo/Redo restores the attributions recorded with the state.
	if (!bActive || GIsTransacting || IsUndoRedoInProgress())
	{
		return;
	}

	const FString ClientKey = ResolveWritingClientKey();
	if (ClientKey == ExternalClientKey)
	{
		ReportExternalWrite(FString::Printf(
			TEXT("'%s' of the staged %s was changed outside any session handle. Open a handle with the subsystem's open_collection_session or open_instance_session at the start of the script, and edit the staged objects it returns."),
			*Thing, *GetNameSafe(GetSourceAsset())));
	}

	const FMetaHumanSessionClientChanges* Changes = GetChangesByClient().Find(ClientKey);
	if (!Changes || !Changes->Changes.Contains(Thing))
	{
		RecordState();
		GetMutableChangesByClient().FindOrAdd(ClientKey).Changes.Add(Thing);
	}
}

void UMetaHumanEditingSessionBase::ReportExternalWrite(const FString& Message)
{
	UE_LOGFMT(LogMetaHumanCharacterPaletteEditor, Error, "MetaHuman editing session: {Message}", Message);
	UnreportedExternalWrites.Add(Message);
}

void UMetaHumanEditingSessionBase::OnChangesResolved(const FText& HandleCloseReason)
{
	CloseScriptHandles(HandleCloseReason);
}

TValueOrError<void, FText> UMetaHumanEditingSessionBase::CheckOtherClientsChanges(const UMetaHumanSessionHandleBase& Caller, bool bIncludeOtherClientsChanges, const FText& Operation) const
{
	if (bIncludeOtherClientsChanges || Caller.GetClientKind() != EMetaHumanSessionClientKind::Script || !HasAnyUnappliedEdits())
	{
		return MakeValue();
	}

	TArray<FString> OtherClients;
	for (const TPair<FString, FMetaHumanSessionClientChanges>& Pair : GetChangesByClient())
	{
		if (Pair.Key != Caller.GetClientKey() && !Pair.Value.Changes.IsEmpty())
		{
			OtherClients.Add(Pair.Key == UserClientKey ? TEXT("the user") : (Pair.Key == ExternalClientKey ? TEXT("writes made outside any session handle") : Pair.Key));
		}
	}
	if (OtherClients.IsEmpty())
	{
		return MakeValue();
	}

	return MakeError(FText::Format(
		LOCTEXT("OtherClientsChangesFmt", "{0} refused: the session also has unapplied changes by {1}. Pass include_other_clients_changes=True to include them. Writes to staged objects made without a handle call in the same frame count as other clients' changes."),
		Operation, FText::FromString(FString::Join(OtherClients, TEXT(", ")))));
}

void UMetaHumanEditingSessionBase::ReleaseIfUnused()
{
	if (UMetaHumanCollectionEditingSubsystem* Subsystem = Cast<UMetaHumanCollectionEditingSubsystem>(GetOuter()))
	{
		Subsystem->ReleaseSessionIfUnused(this);
	}
}

bool UMetaHumanEditingSessionBase::ValidateSelectionSlot(const FMetaHumanPipelineSlotSelection& Selection, const TCHAR* Operation) const
{
	const UMetaHumanCollection* Collection = StagedInstance->GetMetaHumanCollection();
	const UMetaHumanCharacterPipeline* SlotOwnerPipeline = nullptr;
	if (!Collection || !Collection->TryResolvePipeline(Selection.ParentItemPath, SlotOwnerPipeline))
	{
		RaiseSessionScriptError(Operation, TEXT("the selection's parent item path doesn't resolve to a pipeline in the staged Collection."));
		return false;
	}

	if (!SlotOwnerPipeline->GetSpecification()->Slots.Contains(Selection.SlotName))
	{
		RaiseSessionScriptError(Operation, TEXT("the slot doesn't exist on the pipeline. Use the Collection's GetItemKeysForSlot to find valid slots and items."));
		return false;
	}

	if (Selection.SelectedItem.IsNull())
	{
		return true;
	}

	const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
	FMetaHumanCharacterPaletteItem Item;
	if (!Collection->TryResolveItem(Selection.GetSelectedItemPath(), ContainingPalette, Item))
	{
		RaiseSessionScriptError(Operation, TEXT("the selected item doesn't exist in the staged Collection."));
		return false;
	}

	if (Item.SlotName != Selection.SlotName)
	{
		RaiseSessionScriptError(Operation, TEXT("the selected item belongs to a different slot."));
		return false;
	}

	return true;
}

bool UMetaHumanEditingSessionBase::SetSlotSelection(const FMetaHumanPipelineSlotSelection& Selection)
{
	if (!CanModifyStagedInstance() || !ValidateSelectionSlot(Selection, TEXT("SetSlotSelection")))
	{
		return false;
	}

	StagedInstance->Modify();
	StagedInstance->SetSingleSlotSelection(Selection.ParentItemPath, Selection.SlotName, Selection.SelectedItem);
	AttributeChange(DescribeSlotSelection(Selection));
	OnStagedInstanceAuthored();
	return true;
}

bool UMetaHumanEditingSessionBase::AddSlotSelection(const FMetaHumanPipelineSlotSelection& Selection)
{
	if (!CanModifyStagedInstance() || !ValidateSelectionSlot(Selection, TEXT("AddSlotSelection")))
	{
		return false;
	}

	if (Selection.SelectedItem.IsNull())
	{
		RaiseSessionScriptError(TEXT("AddSlotSelection"), TEXT("an item key is required. Use SetSlotSelection with an empty item key to clear a slot."));
		return false;
	}

	if (StagedInstance->ContainsSlotSelection(Selection))
	{
		RaiseSessionScriptError(TEXT("AddSlotSelection"), TEXT("the item is already selected."));
		return false;
	}

	const UMetaHumanCharacterPipeline* SlotOwnerPipeline = nullptr;
	verify(StagedInstance->GetMetaHumanCollection()->TryResolvePipeline(Selection.ParentItemPath, SlotOwnerPipeline));
	FMetaHumanPaletteItemKey ExistingItemKey;
	if (!SlotOwnerPipeline->GetSpecification()->Slots[Selection.SlotName].bAllowsMultipleSelection
		&& StagedInstance->TryGetAnySlotSelection(Selection.ParentItemPath, Selection.SlotName, ExistingItemKey))
	{
		RaiseSessionScriptError(TEXT("AddSlotSelection"), TEXT("the slot allows only one selection. Use SetSlotSelection to replace it."));
		return false;
	}

	StagedInstance->Modify();
	verify(StagedInstance->TryAddSlotSelection(Selection));
	AttributeChange(DescribeSlotSelection(Selection));
	OnStagedInstanceAuthored();
	return true;
}

bool UMetaHumanEditingSessionBase::RemoveSlotSelection(const FMetaHumanPipelineSlotSelection& Selection)
{
	if (!CanModifyStagedInstance())
	{
		return false;
	}

	if (!StagedInstance->ContainsSlotSelection(Selection))
	{
		RaiseSessionScriptError(TEXT("RemoveSlotSelection"), TEXT("the selection doesn't exist on the staged Instance."));
		return false;
	}

	StagedInstance->Modify();
	verify(StagedInstance->TryRemoveSlotSelection(Selection));
	AttributeChange(DescribeSlotSelection(Selection));
	OnStagedInstanceAuthored();
	return true;
}

bool UMetaHumanEditingSessionBase::SetInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Values)
{
	if (!CanModifyStagedInstance())
	{
		return false;
	}

	if (!Values.GetPropertyBagStruct() || Values.GetPropertyBagStruct()->GetPropertyDescs().IsEmpty())
	{
		RaiseSessionScriptError(TEXT("SetInstanceParameterOverrides"), TEXT("the property bag contains no parameters."));
		return false;
	}

	const UMetaHumanCollection* Collection = StagedInstance->GetMetaHumanCollection();
	const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
	FMetaHumanCharacterPaletteItem Item;
	if (!ItemPath.IsEmpty() && (!Collection || !Collection->TryResolveItem(ItemPath, ContainingPalette, Item)))
	{
		RaiseSessionScriptError(TEXT("SetInstanceParameterOverrides"), TEXT("the item path doesn't resolve to an item in the staged Collection."));
		return false;
	}

	StagedInstance->Modify();
	StagedInstance->OverrideInstanceParameters(ItemPath, Values);
	AttributeChange(DescribeInstanceParameters(ItemPath));
	OnStagedInstanceAuthored();
	return true;
}

bool UMetaHumanEditingSessionBase::ClearInstanceParameterOverrides(const FMetaHumanPaletteItemPath& ItemPath)
{
	if (!CanModifyStagedInstance())
	{
		return false;
	}

	StagedInstance->Modify();
	StagedInstance->ClearOverriddenInstanceParameters(ItemPath);
	AttributeChange(DescribeInstanceParameters(ItemPath));
	OnStagedInstanceAuthored();
	return true;
}

bool UMetaHumanEditingSessionBase::ClearAllInstanceParameterOverrides()
{
	if (!CanModifyStagedInstance())
	{
		return false;
	}

	StagedInstance->Modify();
	StagedInstance->ClearAllOverriddenInstanceParameters();
	AttributeChange(TEXT("Parameters (all)"));
	OnStagedInstanceAuthored();
	return true;
}

#undef LOCTEXT_NAMESPACE
