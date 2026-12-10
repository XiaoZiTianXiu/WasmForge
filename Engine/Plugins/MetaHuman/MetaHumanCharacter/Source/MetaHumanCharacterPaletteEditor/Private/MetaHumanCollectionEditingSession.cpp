// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCollectionEditingSession.h"

#include "MetaHumanCharacterPaletteEditorAnalytics.h"
#include "MetaHumanCollection.h"
#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanEditingSessionUtils.h"
#include "MetaHumanInstance.h"
#include "MetaHumanWardrobeItem.h"
#include "Editor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/TransactionObjectEvent.h"
#include "ScopedTransaction.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

namespace
{
FString DescribeItem(const FMetaHumanPaletteItemKey& ItemKey)
{
	return FString::Printf(TEXT("Item %s"), *ItemKey.ToDebugString());
}
}

void UMetaHumanCollectionEditingSession::Initialize(UMetaHumanCollection* InCollection)
{
	check(InCollection && !SourceCollection);
	SourceCollection = InCollection;
	// Older assets may lack the flag, which would make direct settings and Apply unrecordable.
	SourceCollection->SetFlags(RF_Transactional);
	SourceCollection->MarkAuthoringObjectsTransactional();
	StagedCollection = DuplicateObject<UMetaHumanCollection>(InCollection, this);
	// Staging is owned by the session, not independently kept alive like its source asset.
	StagedCollection->ClearFlags(RF_Standalone);
	StagedCollection->MarkAsSessionStagingCopy();
	StagedCollection->SetFlags(RF_Transactional);
	StagedCollection->MarkAuthoringObjectsTransactional();
	StagedCollection->SetQuality(EMetaHumanCharacterPaletteBuildQuality::Preview);
	StagedInstance = DuplicateObject<UMetaHumanInstance>(static_cast<UMetaHumanInstance*>(InCollection->GetMutableDefaultInstance()), this);
	StagedInstance->ClearFlags(RF_Standalone);
	StagedInstance->MarkAsSessionStagingCopy();
	StagedInstance->SetFlags(RF_Transient | RF_Transactional);
	StagedInstance->SetMetaHumanCollection(StagedCollection);
	SourceCollection->OnCollectionBuilt.AddUObject(this, &UMetaHumanCollectionEditingSession::OnSourceCollectionBuilt);
	CaptureStagedItems();
	bActive = true;
}

void UMetaHumanCollectionEditingSession::Deactivate()
{
	CloseAllHandles(LOCTEXT("SessionReleasedReason", "the session was released"));
	bActive = false;
	if (SourceCollection)
	{
		SourceCollection->OnCollectionBuilt.RemoveAll(this);
	}

	// The transaction buffer can keep released staging alive, so free its preview data now.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);
	if (StagedInstance)
	{
		StagedInstance->ClearAssemblyOutput();
	}
	if (StagedCollection)
	{
		StagedCollection->ClearBuiltData();
	}
}

bool UMetaHumanCollectionEditingSession::IsDirectCollectionSetting(const FProperty* Property)
{
	return UMetaHumanCollection::IsDirectCollectionSetting(Property);
}

void UMetaHumanCollectionEditingSession::CommitDirectCollectionSetting(const FProperty* Property)
{
	if (!bActive || !SourceCollection || !StagedCollection || !IsDirectCollectionSetting(Property))
	{
		return;
	}

	if (!Property->Identical_InContainer(SourceCollection, StagedCollection))
	{
		SourceCollection->Modify();
		Property->CopyCompleteValue_InContainer(SourceCollection, StagedCollection);
		SourceCollection->MarkPackageDirty();
		OnDirectSettingsChanged.Broadcast();
	}
}

void UMetaHumanCollectionEditingSession::NotifySourcePropertyChanged(const FProperty* Property)
{
	if (!bActive || bBusy || !SourceCollection || !StagedCollection
		|| !IsDirectCollectionSetting(Property))
	{
		return;
	}

	Property->CopyCompleteValue_InContainer(StagedCollection, SourceCollection);
	OnDirectSettingsChanged.Broadcast();
}

void UMetaHumanCollectionEditingSession::SynchronizeDirectCollectionSettings()
{
	for (TFieldIterator<FProperty> Property(UMetaHumanCollection::StaticClass()); Property; ++Property)
	{
		if (IsDirectCollectionSetting(*Property))
		{
			Property->CopyCompleteValue_InContainer(StagedCollection, SourceCollection);
		}
	}
}

void UMetaHumanCollectionEditingSession::OnSourceCollectionBuilt()
{
	if (!bActive || bBusy || HasUnappliedEdits() || !SourceCollection || !StagedCollection || !StagedInstance)
	{
		return;
	}

	// Build delegates run inside the caller's transaction. Following a build isn't an edit, and the
	// staleness guard in EndUndoRedo relies on this resync not being recorded.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);
	ResynchronizeFromSource();
}

UObject* UMetaHumanCollectionEditingSession::GetSourceAsset() const
{
	return SourceCollection;
}

bool UMetaHumanCollectionEditingSession::IsCurrentStagedObject(const UObject* Object) const
{
	if (!StagedCollection || !StagedInstance)
	{
		return false;
	}
	if (Object == StagedInstance || Object->IsIn(StagedInstance) || Object == StagedCollection)
	{
		return true;
	}
	if (!Object->IsIn(StagedCollection))
	{
		return false;
	}

	// Resyncs replace the staged Collection's pipeline and internal Wardrobe Items, not the Collection itself.
	// Only those authoring objects are checked; anything else inside the Collection, such as built data, counts as current.
	const UObject* TopLevelObject = Object;
	while (TopLevelObject->GetOuter() != StagedCollection)
	{
		TopLevelObject = TopLevelObject->GetOuter();
	}
	if (TopLevelObject->IsA<UMetaHumanCollectionPipeline>())
	{
		return TopLevelObject == StagedCollection->GetPipeline();
	}
	if (TopLevelObject->IsA<UMetaHumanWardrobeItem>())
	{
		return StagedCollection->GetItems().ContainsByPredicate([TopLevelObject](const FMetaHumanCharacterPaletteItem& Item)
		{
			return Item.WardrobeItem == TopLevelObject;
		});
	}
	return true;
}

TValueOrError<void, FText> UMetaHumanCollectionEditingSession::TryDiscardChanges()
{
	TValueOrError<void, FText> Result = DiscardChangesInternal();
	if (Result.HasValue())
	{
		OnChangesResolved(LOCTEXT("EditsDiscardedReason", "the session's edits were discarded"));
	}
	return Result;
}

TValueOrError<void, FText> UMetaHumanCollectionEditingSession::DiscardChangesInternal()
{
	if (!bActive || bBusy || bUndoRedoInProgress || !SourceCollection || !StagedCollection || !StagedInstance)
	{
		return MakeError(LOCTEXT("DiscardInactiveOrBusy", "DiscardChanges: the session is inactive or busy."));
	}

	RecordState();
	State.bCollectionHasUnappliedEdits = false;
	State.bCollectionHasUnappliedBuildEdits = false;
	State.bInstanceHasUnappliedEdits = false;
	State.bSourceChangedWhileEditing = false;
	State.bRetiredStagingGraphTransacted = false;
	State.ChangesByClient.Reset();
	ResynchronizeFromSource();
	return MakeValue();
}

void UMetaHumanCollectionEditingSession::ResynchronizeFromSource()
{
	NoteStagingResync();
	StagedCollection->CopyContentsFrom(SourceCollection);
	SynchronizeDirectCollectionSettings();
	StagedCollection->SetQuality(EMetaHumanCharacterPaletteBuildQuality::Preview);
	StagedInstance->CopyContentsFrom(SourceCollection->GetMutableDefaultInstance());
	StagedInstance->SetMetaHumanCollection(StagedCollection);
	CaptureStagedItems();
	OnChangesApplied.Broadcast(/*bStagedCollectionReplaced=*/ true);
}

UMetaHumanCollectionPipeline* UMetaHumanCollectionEditingSession::GetStagedPipeline() const
{
	return StagedCollection ? StagedCollection->GetMutablePipeline() : nullptr;
}

bool UMetaHumanCollectionEditingSession::CanModifyStagedInstance() const
{
	return CanModifyStaging();
}

void UMetaHumanCollectionEditingSession::OnStagedInstanceAuthored()
{
	MarkInstanceEdited();
}

bool UMetaHumanCollectionEditingSession::CanModifyStaging() const
{
	if (!bActive || bBusy || !StagedCollection || !StagedInstance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot modify Collection staging: the session is inactive or busy applying/unpacking changes."));
		return false;
	}
	return true;
}

void UMetaHumanCollectionEditingSession::SetPipelineFromClass(TSubclassOf<UMetaHumanCollectionPipeline> PipelineClass)
{
	if (!CanModifyStaging())
	{
		return;
	}
	if (!PipelineClass || PipelineClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Provide a concrete, current MetaHuman Collection Pipeline class."));
		return;
	}
	StagedCollection->Modify();
	StagedCollection->SetPipelineFromClass(PipelineClass);
	AttributeChange(TEXT("Pipeline"));
	MarkCollectionEdited();
}

void UMetaHumanCollectionEditingSession::SetPipeline(UMetaHumanCollectionPipeline* SourcePipeline)
{
	if (!CanModifyStaging())
	{
		return;
	}
	if (!IsValid(SourcePipeline) || SourcePipeline->IsTemplate())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Provide a valid Collection Pipeline instance, not a class default or archetype."));
		return;
	}
	StagedCollection->Modify();
	StagedCollection->SetPipeline(DuplicateObject<UMetaHumanCollectionPipeline>(SourcePipeline, StagedCollection));
	AttributeChange(TEXT("Pipeline"));
	MarkCollectionEdited();
}

FMetaHumanPaletteItemKey UMetaHumanCollectionEditingSession::AddPrincipalAsset(FName SlotName, const FSoftObjectPath& PrincipalAsset)
{
	FMetaHumanPaletteItemKey NewKey;
	if (!CanModifyStaging())
	{
		return NewKey;
	}
	// The palette validates inside the add, so a refused add still leaves this Modify in an enclosing transaction
	StagedCollection->Modify();
	if (!StagedCollection->TryAddItemFromPrincipalAsset(SlotName, PrincipalAsset, NewKey))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot add principal asset: check that its asset type and slot are compatible with the staged Collection Pipeline."));
		return FMetaHumanPaletteItemKey();
	}
	AttributeChange(DescribeItem(NewKey));
	MarkCollectionEdited();
	return NewKey;
}

FMetaHumanPaletteItemKey UMetaHumanCollectionEditingSession::AddWardrobeItem(FName SlotName, UMetaHumanWardrobeItem* WardrobeItem)
{
	FMetaHumanPaletteItemKey NewKey;
	if (!CanModifyStaging())
	{
		return NewKey;
	}
	if (!WardrobeItem)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot add Wardrobe Item: provide a valid Wardrobe Item."));
		return NewKey;
	}
	// The palette validates inside the add, so a refused add still leaves this Modify in an enclosing transaction
	StagedCollection->Modify();
	if (!StagedCollection->TryAddItemFromWardrobeItem(SlotName, WardrobeItem, NewKey))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot add Wardrobe Item: it must be a Wardrobe Item asset with a principal asset compatible with the staged Collection Pipeline's slot. See the log for the reason."));
		return FMetaHumanPaletteItemKey();
	}
	AttributeChange(DescribeItem(NewKey));
	MarkCollectionEdited();
	return NewKey;
}

bool UMetaHumanCollectionEditingSession::RemoveItem(const FMetaHumanPaletteItemKey& ItemKey)
{
	if (!CanModifyStaging())
	{
		return false;
	}
	if (!StagedCollection->ContainsItem(ItemKey))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot remove Collection item: the item key was not found."));
		return false;
	}
	StagedCollection->Modify();
	if (!StagedCollection->TryRemoveItem(ItemKey))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot remove Collection item: the staged Collection rejected the removal."));
		return false;
	}
	bool bInstanceChanged = false;
	for (const FMetaHumanPipelineSlotSelection& Selection : StagedInstance->GetSlotSelections())
	{
		if (Selection.ParentItemPath.IsEmpty() && Selection.SelectedItem == ItemKey)
		{
			StagedInstance->Modify();
			bInstanceChanged |= StagedInstance->TryRemoveSlotSelection(Selection);
		}
	}
	const FMetaHumanPaletteItemPath ItemPath(ItemKey);
	if (StagedInstance->GetInstanceParameterOverrides(ItemPath).IsValid())
	{
		StagedInstance->Modify();
		StagedInstance->ClearOverriddenInstanceParameters(ItemPath);
		bInstanceChanged = true;
	}
	AttributeChange(DescribeItem(ItemKey));
	MarkCollectionEdited();
	if (bInstanceChanged)
	{
		MarkInstanceEdited();
	}
	return true;
}

bool UMetaHumanCollectionEditingSession::DoesItemChangeAffectBuild(const FMetaHumanCharacterPaletteItem& ExistingItem, const FMetaHumanCharacterPaletteItem& NewItem)
{
	for (TFieldIterator<FProperty> Property(FMetaHumanCharacterPaletteItem::StaticStruct()); Property; ++Property)
	{
		if (Property->GetFName() != GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterPaletteItem, DisplayName)
			&& !Property->Identical_InContainer(&ExistingItem, &NewItem))
		{
			return true;
		}
	}
	return false;
}

bool UMetaHumanCollectionEditingSession::UpdateItem(const FMetaHumanPaletteItemKey& ItemKey, const FMetaHumanCharacterPaletteItem& NewItem)
{
	if (!CanModifyStaging())
	{
		return false;
	}
	FMetaHumanCharacterPaletteItem ExistingItem;
	if (!StagedCollection->TryFindItem(ItemKey, ExistingItem))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot update Collection item: the item key was not found."));
		return false;
	}
	const FMetaHumanPaletteItemKey NewKey = NewItem.GetItemKey();
	if (NewKey != ItemKey && StagedCollection->ContainsItem(NewKey))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot update Collection item: the new item key conflicts with another item."));
		return false;
	}
	if (FMetaHumanCharacterPaletteItem::StaticStruct()->CompareScriptStruct(&ExistingItem, &NewItem, PPF_None))
	{
		return true;
	}

	const bool bAffectsBuild = DoesItemChangeAffectBuild(ExistingItem, NewItem);
	StagedCollection->Modify();
	const bool bUpdated = bAffectsBuild
		? StagedCollection->TryReplaceItem(ItemKey, NewItem)
		: StagedCollection->TryUpdateItemNonBuildProperties(ItemKey, NewItem);
	if (!bUpdated)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot update Collection item: the staged item could not be updated."));
		return false;
	}
	const bool bIsVariationRename = NewKey != ItemKey && ItemKey.ReferencesSameAsset(NewKey)
		&& ExistingItem.WardrobeItem == NewItem.WardrobeItem && ExistingItem.SlotName == NewItem.SlotName;
	const bool bInstanceChanged = bIsVariationRename && StagedInstance->TryRemapRootItemKey(ItemKey, NewKey);
	if (bUndoRedoInProgress)
	{
		bUndoHasStagedAuthoringChanges = true;
		bUndoHasStagedBuildChanges |= bAffectsBuild;
		bUndoHasInstanceChanges |= bInstanceChanged;
		return true;
	}

	// Callbacks may Apply synchronously: publish the entire edit before notifying, never re-dirty afterward.
	AttributeChange(DescribeItem(ItemKey));
	if (NewKey != ItemKey)
	{
		AttributeChange(DescribeItem(NewKey));
	}
	RecordState();
	CaptureStagedItems();
	State.bCollectionHasUnappliedEdits = true;
	State.bCollectionHasUnappliedBuildEdits |= bAffectsBuild;
	State.bInstanceHasUnappliedEdits |= bInstanceChanged;
	if (NewKey != ItemKey)
	{
		OnItemKeyChanged.Broadcast(ItemKey, NewKey);
	}
	if (bAffectsBuild)
	{
		OnCollectionBuildInvalidated.Broadcast();
	}
	if (bInstanceChanged)
	{
		OnInstanceChanged.Broadcast();
	}
	OnSessionChanged.Broadcast();
	return true;
}

TValueOrError<void, FText> UMetaHumanCollectionEditingSession::TryApplyChanges(bool bOverwriteUndoConflict)
{
	TValueOrError<void, FText> Result = ApplyChangesInternal(FInstancedStruct(), false, bOverwriteUndoConflict);
	if (Result.HasValue())
	{
		OnChangesResolved(LOCTEXT("EditsAppliedReason", "the session's edits were applied"));
	}
	return Result;
}

TValueOrError<void, FText> UMetaHumanCollectionEditingSession::TryApplyChangesWithBuildInput(const FInstancedStruct& BuildInput, bool bOverwriteUndoConflict)
{
	TValueOrError<void, FText> Result = ApplyChangesInternal(BuildInput, true, bOverwriteUndoConflict);
	if (Result.HasValue())
	{
		OnChangesResolved(LOCTEXT("EditsAppliedReason", "the session's edits were applied"));
	}
	return Result;
}

TValueOrError<void, FText> UMetaHumanCollectionEditingSession::ApplyChangesInternal(const FInstancedStruct& BuildInput, bool bForceCollectionBuild, bool bOverwriteUndoConflict)
{
	if (!bActive || !SourceCollection || !StagedCollection || !StagedInstance || bBusy || bUndoRedoInProgress)
	{
		return MakeError(LOCTEXT("ApplyInvalidOrBusy", "Cannot apply MetaHuman Collection edits: editing session is invalid or already applying."));
	}
	if (HasUndoConflict() && !bOverwriteUndoConflict)
	{
		return MakeError(State.bRetiredStagingGraphTransacted
			? LOCTEXT("ApplyRetiredGraphConflict", "MetaHuman Collection edits were not applied: an Undo/Redo changed an earlier version of the staged Collection, so that change isn't part of what would be applied. To apply anyway, confirm in the asset editor or, from Python, ask the user and then pass overwrite_undo_conflict=True. Otherwise discard the staged edits.")
			: LOCTEXT("ApplyCommittedUndoConflict", "MetaHuman Collection edits were not applied: an Undo/Redo changed the committed Collection after these edits were staged, and applying would overwrite that change. To apply anyway, confirm in the asset editor or, from Python, ask the user and then pass overwrite_undo_conflict=True. Otherwise discard the staged edits."));
	}
	// The argument may be a payload in contents replaced by CopyContentsFrom.
	const FInstancedStruct BuildInputSnapshot = BuildInput;
	bBusy = true;
	ON_SCOPE_EXIT
	{
		bBusy = false;
	};

	// One undoable step: Undo restores the committed Collection, the staging and this session's state together.
	TOptional<FScopedTransaction> Transaction;
	if (!GIsTransacting)
	{
		Transaction.Emplace(LOCTEXT("ApplyCollectionTransaction", "Apply MetaHuman Collection Changes"));
	}
	RecordState();
	State.bSourceChangedWhileEditing = false;
	State.bRetiredStagingGraphTransacted = false;

	SynchronizeDirectCollectionSettings();
	const bool bHasEdits = HasCollectionEdits() || HasInstanceEdits();
	if (!bForceCollectionBuild && bHasEdits && !HasCollectionBuildEdits() && CanCommitStagedItemsWithoutBuild())
	{
		// Cosmetic item edits and Instance selection/parameter edits don't affect the Collection's built data.
		if (HasCollectionEdits())
		{
			SourceCollection->Modify();
			for (const FMetaHumanCharacterPaletteItem& StagedItem : StagedCollection->GetItems())
			{
				verify(SourceCollection->TryUpdateItemNonBuildProperties(StagedItem.GetItemKey(), StagedItem));
			}
		}
		if (HasInstanceEdits())
		{
			UMetaHumanInstance* DefaultInstance = SourceCollection->GetMutableDefaultInstance();
			DefaultInstance->CopyContentsFrom(StagedInstance);
			DefaultInstance->SetMetaHumanCollection(SourceCollection);
			DefaultInstance->NotifyAssemblyOutputInvalidated();
			StagedInstance->CopyContentsFrom(DefaultInstance);
			StagedInstance->SetMetaHumanCollection(StagedCollection);
		}
		SourceCollection->MarkPackageDirty();
		State.bCollectionHasUnappliedEdits = false;
		State.bInstanceHasUnappliedEdits = false;
		State.ChangesByClient.Reset();
		CaptureStagedItems();
		OnChangesApplied.Broadcast(/*bStagedCollectionReplaced=*/ false);
		return MakeValue();
	}

	// Build-affecting edits, supplied build input and explicit no-edit rebuilds use the Production path.

	SourceCollection->CopyContentsFrom(StagedCollection);
	UMetaHumanInstance* DefaultInstance = SourceCollection->GetMutableDefaultInstance();
	DefaultInstance->CopyContentsFrom(StagedInstance);
	DefaultInstance->SetMetaHumanCollection(SourceCollection);
	SourceCollection->SetQuality(EMetaHumanCharacterPaletteBuildQuality::Production);
	SourceCollection->MarkPackageDirty();

	FScopedSlowTask SlowTask(0, NSLOCTEXT("MetaHumanCharacterPaletteEditor", "BuildProductionCollectionSlowTask", "Building Collection for Production..."));
	SlowTask.MakeDialog();

	UE::MetaHuman::Analytics::RecordBuildCollectionEvent(SourceCollection);

	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	SourceCollection->Build(BuildInputSnapshot, UMetaHumanCollection::FOnBuildComplete::CreateLambda(
		[&BuildStatus](EMetaHumanBuildStatus InStatus)
		{
			BuildStatus = InStatus;
		}));
	if (BuildStatus != EMetaHumanBuildStatus::Succeeded)
	{
		// Even an explicit rebuild with no tracked edit needs a retry path in the editor.
		MarkCollectionEdited();
		return MakeError(LOCTEXT("ApplyBuildFailed", "MetaHuman Collection Production build failed (check the Pipeline and build log). The committed Collection is explicitly unbuilt; staged edits remain available for correction."));
	}

	// Validation may fix up committed items. Keep the shared preview in sync without
	// replacing either UObject (the UI and Python both retain pointers into them).
	StagedCollection->CopyContentsFrom(SourceCollection);
	SynchronizeDirectCollectionSettings();
	StagedCollection->SetQuality(EMetaHumanCharacterPaletteBuildQuality::Preview);
	StagedInstance->CopyContentsFrom(DefaultInstance);
	StagedInstance->SetMetaHumanCollection(StagedCollection);
	State.bCollectionHasUnappliedEdits = false;
	State.bCollectionHasUnappliedBuildEdits = false;
	State.bInstanceHasUnappliedEdits = false;
	State.ChangesByClient.Reset();
	CaptureStagedItems();
	OnChangesApplied.Broadcast(/*bStagedCollectionReplaced=*/ true);
	return MakeValue();
}

bool UMetaHumanCollectionEditingSession::CanCommitStagedItemsWithoutBuild() const
{
	if (!HasCollectionEdits())
	{
		return true;
	}
	// An unbuilt source has no built data to keep, so Apply builds it as before.
	const TArray<FMetaHumanCharacterPaletteItem>& StagedItems = StagedCollection->GetItems();
	if (!SourceCollection->IsBuilt() || StagedItems.Num() != SourceCollection->GetItems().Num())
	{
		return false;
	}
	for (const FMetaHumanCharacterPaletteItem& StagedItem : StagedItems)
	{
		if (!SourceCollection->ContainsItem(StagedItem.GetItemKey()))
		{
			return false;
		}
	}
	return true;
}

TValueOrError<void, FText> UMetaHumanCollectionEditingSession::TryUnpackCommittedAssets()
{
	if (!bActive || !SourceCollection || bBusy || bUndoRedoInProgress
		|| HasUnappliedEdits() || HasUndoConflict())
	{
		return MakeError(LOCTEXT("UnpackNotClean", "Unpack requires a clean Collection session. Apply or discard its edits and resolve conflicts first."));
	}
	TValueOrError<void, FText> Validation = UE::MetaHuman::Private::ValidateCollectionForUnpack(SourceCollection);
	if (Validation.HasError())
	{
		return Validation;
	}

	bBusy = true;
	return UE::MetaHuman::Private::UnpackValidatedCollection(SourceCollection, [Session = TStrongObjectPtr<UMetaHumanCollectionEditingSession>(this)]()
	{
		Session->bBusy = false;
	});
}

void UMetaHumanCollectionEditingSession::MarkCollectionEdited()
{
	if (bUndoRedoInProgress)
	{
		bUndoHasStagedAuthoringChanges = true;
		bUndoHasStagedBuildChanges = true;
		return;
	}
	RecordState();
	CaptureStagedItems();
	State.bCollectionHasUnappliedEdits = true;
	State.bCollectionHasUnappliedBuildEdits = true;
	OnCollectionBuildInvalidated.Broadcast();
	OnSessionChanged.Broadcast();
}

void UMetaHumanCollectionEditingSession::RecordState()
{
	if (bUndoRedoInProgress || !GUndo)
	{
		return;
	}
	// Set before Modify, so the recorded state names the staging graph it was recorded against.
	State.UntransactedResyncCount = UntransactedResyncCount;
	Modify();
	++State.Revision;
}

void UMetaHumanCollectionEditingSession::NoteStagingResync()
{
	if (GUndo && !bUndoRedoInProgress)
	{
		RecordState();
	}
	else
	{
		// Any state recorded before this point now describes a replaced staging graph.
		++UntransactedResyncCount;
	}
}

void UMetaHumanCollectionEditingSession::CaptureStagedItems()
{
	if (StagedCollection)
	{
		LastObservedItems = StagedCollection->GetItems();
	}
}

bool UMetaHumanCollectionEditingSession::DoStagedItemChangesAffectBuild() const
{
	const TArray<FMetaHumanCharacterPaletteItem>& CurrentItems = StagedCollection->GetItems();
	if (CurrentItems.Num() != LastObservedItems.Num())
	{
		return true;
	}
	for (int32 Index = 0; Index < CurrentItems.Num(); ++Index)
	{
		if (DoesItemChangeAffectBuild(LastObservedItems[Index], CurrentItems[Index]))
		{
			return true;
		}
	}
	return false;
}

void UMetaHumanCollectionEditingSession::MarkCollectionCosmeticEdited()
{
	if (bUndoRedoInProgress)
	{
		bUndoHasStagedAuthoringChanges = true;
		return;
	}
	RecordState();
	CaptureStagedItems();
	State.bCollectionHasUnappliedEdits = true;
	OnSessionChanged.Broadcast();
}

void UMetaHumanCollectionEditingSession::MarkInstanceEdited()
{
	if (bUndoRedoInProgress)
	{
		bUndoHasInstanceChanges = true;
		return;
	}
	RecordState();
	State.bInstanceHasUnappliedEdits = true;
	OnInstanceChanged.Broadcast();
	OnSessionChanged.Broadcast();
}

void UMetaHumanCollectionEditingSession::NotifyStagedInstanceModified()
{
	if (CanModifyStaging())
	{
		AttributeChange(TEXT("Staged Instance"));
		MarkInstanceEdited();
	}
}

void UMetaHumanCollectionEditingSession::NotifyStagedCollectionModified()
{
	if (CanModifyStaging())
	{
		AttributeChange(TEXT("Staged Collection"));
		MarkCollectionEdited();
	}
}

void UMetaHumanCollectionEditingSession::NotifyStagedPropertyChanged(UObject* ChangedObject, FPropertyChangedEvent& Event)
{
	if (ChangedObject == StagedCollection && IsDirectCollectionSetting(Event.MemberProperty))
	{
		CommitDirectCollectionSetting(Event.MemberProperty);
		return;
	}

	if (ChangedObject == StagedInstance || (StagedInstance && ChangedObject->IsIn(StagedInstance)))
	{
		AttributeChange(UE::MetaHuman::Private::DescribePropertyChange(this, ChangedObject, Event));
		MarkInstanceEdited();
	}
	else if (ChangedObject == StagedCollection || (StagedCollection && ChangedObject->IsIn(StagedCollection)))
	{
		AttributeChange(UE::MetaHuman::Private::DescribePropertyChange(this, ChangedObject, Event));
		MarkCollectionEdited();
	}
}

void UMetaHumanCollectionEditingSession::BeginUndoRedo()
{
	bUndoRedoInProgress = true;
	bUndoRestoredState = false;
	StateBeforeUndoRedo = State;
	bWasDirtyBeforeUndoRedo = HasUnappliedEdits();
	bUndoHasStagedAuthoringChanges = false;
	bUndoHasStagedBuildChanges = false;
	bUndoHasInstanceChanges = false;
	bUndoHasDirectSettingsChanges = false;
	TransactedStagedObjects.Reset();
}

void UMetaHumanCollectionEditingSession::EndUndoRedo(bool bSourceAuthoringChanged, bool bSourceInstanceChanged)
{
	if (!bUndoRedoInProgress)
	{
		return;
	}
	bUndoRedoInProgress = false;
	bBusy = true;
	ON_SCOPE_EXIT
	{
		bBusy = false;
	};

	if (bUndoRestoredState)
	{
		bUndoRestoredState = false;
		if (State.UntransactedResyncCount == UntransactedResyncCount)
		{
			EndExactUndoRedo(bSourceAuthoringChanged);
			return;
		}
		// The restored state describes a staging graph that a later untransacted resync replaced.
		State = StateBeforeUndoRedo;
	}

	UE::MetaHuman::Private::FReferencedObjectCache ReferenceCache;
	for (const TWeakObjectPtr<UObject>& Object : TransactedStagedObjects)
	{
		if (Object.IsValid() && !ReferenceCache.IsObjectReferencedByRoot(StagedCollection, Object.Get())
			&& !ReferenceCache.IsObjectReferencedByRoot(StagedInstance, Object.Get()))
		{
			State.bRetiredStagingGraphTransacted = true;
			break;
		}
	}
	TransactedStagedObjects.Reset();
	if (bUndoHasDirectSettingsChanges)
	{
		SynchronizeDirectCollectionSettings();
		OnDirectSettingsChanged.Broadcast();
	}

	if ((bSourceAuthoringChanged || bSourceInstanceChanged)
		&& (bWasDirtyBeforeUndoRedo || bUndoHasStagedAuthoringChanges || bUndoHasInstanceChanges || HasUndoConflict()))
	{
		State.bSourceChangedWhileEditing = true;
		MarkCollectionCosmeticEdited();
		return;
	}
	if (State.bRetiredStagingGraphTransacted)
	{
		// The restored value belongs to an old graph, not the workspace that Apply would commit.
		MarkCollectionCosmeticEdited();
		return;
	}
	if (bSourceAuthoringChanged)
	{
		NoteStagingResync();
		StagedCollection->CopyContentsFrom(SourceCollection);
		SynchronizeDirectCollectionSettings();
		StagedCollection->SetQuality(EMetaHumanCharacterPaletteBuildQuality::Preview);
		StagedInstance->CopyContentsFrom(SourceCollection->GetMutableDefaultInstance());
		StagedInstance->SetMetaHumanCollection(StagedCollection);
		CaptureStagedItems();
		OnChangesApplied.Broadcast(/*bStagedCollectionReplaced=*/ true);
		return;
	}
	if (bSourceInstanceChanged)
	{
		StagedInstance->CopyContentsFrom(SourceCollection->GetMutableDefaultInstance());
		StagedInstance->SetMetaHumanCollection(StagedCollection);
		OnInstanceChanged.Broadcast();
		OnSessionChanged.Broadcast();
		return;
	}
	if (bUndoHasStagedAuthoringChanges)
	{
		BroadcastUndoneItemKeyChanges();
		if (bUndoHasStagedBuildChanges)
		{
			// A root-pointer undo may reattach a graph retired by a preview build.
			StagedCollection->ReconcileAuthoringUndo();
			MarkCollectionEdited();
		}
		else
		{
			MarkCollectionCosmeticEdited();
		}
	}
	if (bUndoHasInstanceChanges)
	{
		StagedInstance->ClearAssemblyOutput();
		MarkInstanceEdited();
	}
}

void UMetaHumanCollectionEditingSession::EndExactUndoRedo(bool bSourceAuthoringChanged)
{
	// The transaction recorded this session's state along with every staged object it changed, so the
	// restored state already matches the restored staging. Only derived state needs updating.
	TransactedStagedObjects.Reset();
	if (bUndoHasDirectSettingsChanges)
	{
		SynchronizeDirectCollectionSettings();
		OnDirectSettingsChanged.Broadcast();
	}
	if (bUndoHasStagedAuthoringChanges)
	{
		BroadcastUndoneItemKeyChanges();
		if (bUndoHasStagedBuildChanges)
		{
			StagedCollection->ReconcileAuthoringUndo();
		}
	}
	if (bUndoHasInstanceChanges)
	{
		StagedInstance->ClearAssemblyOutput();
	}
	CaptureStagedItems();
	if (bSourceAuthoringChanged)
	{
		// Undoing or redoing an Apply.
		OnChangesApplied.Broadcast(/*bStagedCollectionReplaced=*/ bUndoHasStagedBuildChanges);
	}
	if (bUndoHasStagedBuildChanges)
	{
		OnCollectionBuildInvalidated.Broadcast();
	}
	if (bUndoHasInstanceChanges)
	{
		OnInstanceChanged.Broadcast();
	}
	OnSessionChanged.Broadcast();
}

void UMetaHumanCollectionEditingSession::BroadcastUndoneItemKeyChanges()
{
	const TArray<FMetaHumanCharacterPaletteItem>& CurrentItems = StagedCollection->GetItems();
	TArray<TPair<FMetaHumanPaletteItemKey, FMetaHumanPaletteItemKey>> KeyChanges;
	TSet<FMetaHumanPaletteItemKey> OldKeys;
	TSet<FMetaHumanPaletteItemKey> NewKeys;
	bool bCanRemapKeys = CurrentItems.Num() == LastObservedItems.Num();
	for (int32 Index = 0; bCanRemapKeys && Index < CurrentItems.Num(); ++Index)
	{
		const FMetaHumanPaletteItemKey OldKey = LastObservedItems[Index].GetItemKey();
		const FMetaHumanPaletteItemKey NewKey = CurrentItems[Index].GetItemKey();
		FMetaHumanCharacterPaletteItem Candidate = LastObservedItems[Index];
		Candidate.Variation = CurrentItems[Index].Variation;
		// Infer only variation-only changes at stable positions; never guess across graph replacements or reorders.
		bCanRemapKeys = !OldKeys.Contains(OldKey) && !NewKeys.Contains(NewKey)
			&& FMetaHumanCharacterPaletteItem::StaticStruct()->CompareScriptStruct(&Candidate, &CurrentItems[Index], PPF_None);
		OldKeys.Add(OldKey);
		NewKeys.Add(NewKey);
		if (OldKey != NewKey)
		{
			KeyChanges.Emplace(OldKey, NewKey);
		}
	}
	for (const TPair<FMetaHumanPaletteItemKey, FMetaHumanPaletteItemKey>& Change : KeyChanges)
	{
		bCanRemapKeys &= !OldKeys.Contains(Change.Value);
	}
	if (bCanRemapKeys)
	{
		for (const TPair<FMetaHumanPaletteItemKey, FMetaHumanPaletteItemKey>& Change : KeyChanges)
		{
			OnItemKeyChanged.Broadcast(Change.Key, Change.Value);
		}
	}
}

void UMetaHumanCollectionEditingSession::NotifyObjectTransacted(UObject* ChangedObject, const FTransactionObjectEvent& Event)
{
	if (!bActive || bBusy || !StagedCollection || !SourceCollection)
	{
		return;
	}
	const bool bSingleNotification = !bUndoRedoInProgress;
	if (bSingleNotification)
	{
		BeginUndoRedo();
	}
	if (ChangedObject == this)
	{
		bUndoRestoredState = true;
	}
	else if (ChangedObject == SourceCollection || ChangedObject == StagedCollection)
	{
		const FProperty* ItemsProperty = FindFProperty<FProperty>(UMetaHumanCharacterPalette::StaticClass(), TEXT("Items"));
		if (ChangedObject == StagedCollection && Event.HasNonPropertyChanges())
		{
			bUndoHasStagedAuthoringChanges = true;
			bUndoHasStagedBuildChanges = true;
		}
		for (FName PropertyName : Event.GetChangedProperties())
		{
			const FProperty* Property = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), PropertyName);
			if (IsDirectCollectionSetting(Property))
			{
				bUndoHasDirectSettingsChanges = true;
			}
			else if (ChangedObject == StagedCollection)
			{
				bUndoHasStagedAuthoringChanges = true;
				bUndoHasStagedBuildChanges |= Property != ItemsProperty || DoStagedItemChangesAffectBuild();
			}
		}
	}
	else if (ChangedObject == StagedInstance || (StagedInstance && ChangedObject->IsIn(StagedInstance)))
	{
		bUndoHasInstanceChanges = true;
		if (ChangedObject != StagedInstance)
		{
			TransactedStagedObjects.Add(ChangedObject);
		}
	}
	else if (ChangedObject->IsIn(StagedCollection))
	{
		bUndoHasStagedAuthoringChanges = true;
		bUndoHasStagedBuildChanges = true;
		TransactedStagedObjects.Add(ChangedObject);
	}
	if (bSingleNotification)
	{
		EndUndoRedo(false, false);
	}
}

#undef LOCTEXT_NAMESPACE
