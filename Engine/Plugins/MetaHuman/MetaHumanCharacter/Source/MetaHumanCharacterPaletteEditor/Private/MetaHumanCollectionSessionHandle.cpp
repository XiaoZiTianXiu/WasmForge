// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCollectionSessionHandle.h"

#include "MetaHumanCollection.h"
#include "MetaHumanCollectionEditingSession.h"
#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanEditingSessionUtils.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ScopedSlowTask.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

using UE::MetaHuman::Private::FindDeclaredInstanceParameters;
using UE::MetaHuman::Private::SucceedOrRaiseScriptError;

UMetaHumanCollectionEditingSession* UMetaHumanCollectionSessionHandle::GetSession() const
{
	return Cast<UMetaHumanCollectionEditingSession>(GetSessionBase());
}

UMetaHumanCollection* UMetaHumanCollectionSessionHandle::GetSourceCollection() const
{
	return CheckOpen(TEXT("GetSourceCollection")) ? GetSession()->GetSourceCollection() : nullptr;
}

UMetaHumanCollection* UMetaHumanCollectionSessionHandle::GetStagedCollection() const
{
	return CheckOpen(TEXT("GetStagedCollection")) ? GetSession()->GetStagedCollection() : nullptr;
}

UMetaHumanCollectionPipeline* UMetaHumanCollectionSessionHandle::GetStagedPipeline() const
{
	return CheckOpen(TEXT("GetStagedPipeline")) ? GetSession()->GetStagedPipeline() : nullptr;
}

void UMetaHumanCollectionSessionHandle::SetPipelineFromClass(TSubclassOf<UMetaHumanCollectionPipeline> PipelineClass)
{
	TOptional<FScopedTransaction> Transaction;
	if (BeginTransactedEdit(TEXT("SetPipelineFromClass"), Transaction))
	{
		GetSession()->SetPipelineFromClass(PipelineClass);
	}
}

void UMetaHumanCollectionSessionHandle::SetPipeline(UMetaHumanCollectionPipeline* SourcePipeline)
{
	TOptional<FScopedTransaction> Transaction;
	if (BeginTransactedEdit(TEXT("SetPipeline"), Transaction))
	{
		GetSession()->SetPipeline(SourcePipeline);
	}
}

FMetaHumanPaletteItemKey UMetaHumanCollectionSessionHandle::AddPrincipalAsset(FName SlotName, const FSoftObjectPath& PrincipalAsset)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("AddPrincipalAsset"), Transaction) ? GetSession()->AddPrincipalAsset(SlotName, PrincipalAsset) : FMetaHumanPaletteItemKey();
}

FMetaHumanPaletteItemKey UMetaHumanCollectionSessionHandle::AddWardrobeItem(FName SlotName, UMetaHumanWardrobeItem* WardrobeItem)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("AddWardrobeItem"), Transaction) ? GetSession()->AddWardrobeItem(SlotName, WardrobeItem) : FMetaHumanPaletteItemKey();
}

bool UMetaHumanCollectionSessionHandle::RemoveItem(const FMetaHumanPaletteItemKey& ItemKey)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("RemoveItem"), Transaction) && GetSession()->RemoveItem(ItemKey);
}

bool UMetaHumanCollectionSessionHandle::UpdateItem(const FMetaHumanPaletteItemKey& ItemKey, const FMetaHumanCharacterPaletteItem& NewItem)
{
	TOptional<FScopedTransaction> Transaction;
	return BeginTransactedEdit(TEXT("UpdateItem"), Transaction) && GetSession()->UpdateItem(ItemKey, NewItem);
}

TValueOrError<void, FText> UMetaHumanCollectionSessionHandle::TryApplyChanges(bool bIncludeOtherClientsChanges, bool bOverwriteUndoConflict)
{
	if (!BeginEdit(TEXT("ApplyChanges")))
	{
		return MakeError(LOCTEXT("ApplyClosedHandle", "ApplyChanges: the session handle is closed."));
	}
	TValueOrError<void, FText> Check = CheckOtherClientsChanges(bIncludeOtherClientsChanges, LOCTEXT("ApplyOperation", "ApplyChanges"));
	if (Check.HasError())
	{
		return Check;
	}
	return GetSession()->TryApplyChanges(bOverwriteUndoConflict);
}

TValueOrError<void, FText> UMetaHumanCollectionSessionHandle::TryApplyChangesWithBuildInput(const FInstancedStruct& BuildInput, bool bIncludeOtherClientsChanges, bool bOverwriteUndoConflict)
{
	if (!BeginEdit(TEXT("ApplyChangesWithBuildInput")))
	{
		return MakeError(LOCTEXT("ApplyWithBuildInputClosedHandle", "ApplyChangesWithBuildInput: the session handle is closed."));
	}
	TValueOrError<void, FText> Check = CheckOtherClientsChanges(bIncludeOtherClientsChanges, LOCTEXT("ApplyWithBuildInputOperation", "ApplyChangesWithBuildInput"));
	if (Check.HasError())
	{
		return Check;
	}
	return GetSession()->TryApplyChangesWithBuildInput(BuildInput, bOverwriteUndoConflict);
}

TValueOrError<void, FText> UMetaHumanCollectionSessionHandle::TryDiscardChanges(bool bIncludeOtherClientsChanges)
{
	if (!BeginEdit(TEXT("DiscardChanges")))
	{
		return MakeError(LOCTEXT("DiscardClosedHandle", "DiscardChanges: the session handle is closed."));
	}
	TValueOrError<void, FText> Check = CheckOtherClientsChanges(bIncludeOtherClientsChanges, LOCTEXT("DiscardOperation", "DiscardChanges"));
	if (Check.HasError())
	{
		return Check;
	}
	return GetSession()->TryDiscardChanges();
}

bool UMetaHumanCollectionSessionHandle::ApplyChanges(bool bIncludeOtherClientsChanges, bool bOverwriteUndoConflict)
{
	// A closed handle has already raised its own error.
	if (!CheckOpen(TEXT("ApplyChanges")))
	{
		return false;
	}
	return SucceedOrRaiseScriptError(TryApplyChanges(bIncludeOtherClientsChanges, bOverwriteUndoConflict));
}

bool UMetaHumanCollectionSessionHandle::ApplyChangesWithBuildInput(const FInstancedStruct& BuildInput, bool bIncludeOtherClientsChanges, bool bOverwriteUndoConflict)
{
	if (!CheckOpen(TEXT("ApplyChangesWithBuildInput")))
	{
		return false;
	}
	return SucceedOrRaiseScriptError(TryApplyChangesWithBuildInput(BuildInput, bIncludeOtherClientsChanges, bOverwriteUndoConflict));
}

bool UMetaHumanCollectionSessionHandle::DiscardChanges(bool bIncludeOtherClientsChanges)
{
	if (!CheckOpen(TEXT("DiscardChanges")))
	{
		return false;
	}
	return SucceedOrRaiseScriptError(TryDiscardChanges(bIncludeOtherClientsChanges));
}

bool UMetaHumanCollectionSessionHandle::HasCollectionEdits() const
{
	return CheckOpen(TEXT("HasCollectionEdits")) && GetSession()->HasCollectionEdits();
}

bool UMetaHumanCollectionSessionHandle::HasInstanceEdits() const
{
	return CheckOpen(TEXT("HasInstanceEdits")) && GetSession()->HasInstanceEdits();
}

bool UMetaHumanCollectionSessionHandle::IsBusy() const
{
	return CheckOpen(TEXT("IsBusy")) && GetSession()->IsBusy();
}

TArray<FMetaHumanCharacterInstanceParameter> UMetaHumanCollectionSessionHandle::GetCommittedInstanceParameters(const FMetaHumanPaletteItemPath& ItemPath)
{
	if (!CheckOpen(TEXT("GetCommittedInstanceParameters")))
	{
		return {};
	}

	const UMetaHumanCollection* CommittedCollection = GetSession()->GetSourceCollection();
	if (!CommittedCollection->IsBuilt())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetCommittedInstanceParameters: the committed Collection '%s' isn't built, so it declares no parameters. Call build_preview and use get_instance_parameters, or apply the Collection."),
			*CommittedCollection->GetPathName()));
		return {};
	}

	const FInstancedPropertyBag* DeclaredParameters = FindDeclaredInstanceParameters(CommittedCollection, ItemPath);
	return MakeBoundInstanceParameters(ItemPath, DeclaredParameters ? *DeclaredParameters : FInstancedPropertyBag());
}

bool UMetaHumanCollectionSessionHandle::BuildPreview()
{
	if (!CheckOpen(TEXT("BuildPreview")))
	{
		return false;
	}

	UMetaHumanCollectionEditingSession* CollectionSession = GetSession();
	if (CollectionSession->IsBusy())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("BuildPreview: the session is busy applying, unpacking or finishing an undo. Try again later."));
		return false;
	}

	UMetaHumanCollection* StagedCollection = CollectionSession->GetStagedCollection();
	check(StagedCollection->GetQuality() != EMetaHumanCharacterPaletteBuildQuality::Production);

	FScopedSlowTask SlowTask(0, LOCTEXT("BuildPreviewSlowTask", "Building Collection for Preview..."));
	SlowTask.MakeDialog();

	// No pinned selections: build every item, so that every item's parameters are known
	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	StagedCollection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda(
		[&BuildStatus](EMetaHumanBuildStatus InStatus)
		{
			BuildStatus = InStatus;
		}));
	if (BuildStatus != EMetaHumanBuildStatus::Succeeded)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("BuildPreview: the staged Collection's preview build failed. See the log for the pipeline's error."));
		return false;
	}
	return true;
}

const UMetaHumanCollection* UMetaHumanCollectionSessionHandle::GetCommittedCollectionForParameters() const
{
	const UMetaHumanCollectionEditingSession* CollectionSession = GetSession();
	return CollectionSession ? CollectionSession->GetSourceCollection() : nullptr;
}

void UMetaHumanCollectionSessionHandle::NotifyStagedCollectionModified()
{
	if (BeginEdit(TEXT("NotifyStagedCollectionModified")))
	{
		GetSession()->NotifyStagedCollectionModified();
	}
}

#undef LOCTEXT_NAMESPACE
