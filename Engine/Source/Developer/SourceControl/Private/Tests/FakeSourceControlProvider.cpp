// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/FakeSourceControlProvider.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Features/IModularFeatures.h"
#include "ISourceControlModule.h"
#include "Misc/Guid.h"
#include "SourceControlOperations.h"

namespace UE::SourceControl::Testing
{
	// The modular feature name SourceControlModule uses to enumerate providers.
	// Defined privately inside SourceControl, so we re-declare the same literal here.
	static const FName SourceControlFeatureName(TEXT("SourceControl"));

	//
	// FFakeSourceControlRevision
	//

	bool FFakeSourceControlRevision::Get(FString& InOutFilename, EConcurrency::Type /*InConcurrency*/) const
	{
		if (Data.MockGetFilePath.IsEmpty())
		{
			return false;
		}
		// Like a provider, writes to the given filename when there is one.
		if (InOutFilename.IsEmpty())
		{
			InOutFilename = Data.MockGetFilePath;
		}
		return true;
	}

	//
	// FFakeSourceControlState
	//

	FSourceControlRevisionPtr FFakeSourceControlState::GetHistoryItem(int32 Index) const
	{
		if (!Data.History.IsValidIndex(Index))
		{
			return nullptr;
		}
		return MakeShared<FFakeSourceControlRevision, ESPMode::ThreadSafe>(Data.History[Index]);
	}

	FSourceControlRevisionPtr FFakeSourceControlState::FindHistoryRevision(int32 InRevisionNumber) const
	{
		for (const FFakeAssetRevisionData& Item : Data.History)
		{
			if (Item.RevisionNumber == InRevisionNumber)
			{
				return MakeShared<FFakeSourceControlRevision, ESPMode::ThreadSafe>(Item);
			}
		}
		return nullptr;
	}

	FSourceControlRevisionPtr FFakeSourceControlState::FindHistoryRevision(const FString& InRevision) const
	{
		for (const FFakeAssetRevisionData& Item : Data.History)
		{
			if (Item.Revision == InRevision)
			{
				return MakeShared<FFakeSourceControlRevision, ESPMode::ThreadSafe>(Item);
			}
		}
		return nullptr;
	}

	FSourceControlRevisionPtr FFakeSourceControlState::GetCurrentRevision() const
	{
		if (Data.History.Num() == 0)
		{
			return nullptr;
		}
		return MakeShared<FFakeSourceControlRevision, ESPMode::ThreadSafe>(Data.History[0]);
	}

	//
	// FFakeSourceControlChangelistState
	//

	const TArray<FSourceControlStateRef> FFakeSourceControlChangelistState::GetFilesStates() const
	{
		TArray<FSourceControlStateRef> States;
		if (!bFilesLoaded)
		{
			return States;
		}
		if (!Data.Files.IsEmpty())
		{
			for (const FString& File : Data.Files)
			{
				FFakeSourceControlStateData FileData;
				FileData.Filename = File;
				FileData.bIsCheckedOut = true;
				States.Add(MakeShared<FFakeSourceControlState, ESPMode::ThreadSafe>(MoveTemp(FileData)));
			}
			return States;
		}
		for (int32 Index = 0; Index < Data.NumFiles; ++Index)
		{
			States.Add(MakeShared<FFakeSourceControlState, ESPMode::ThreadSafe>(FFakeSourceControlStateData{}));
		}
		return States;
	}

	//
	// FFakeSourceControlProvider
	//

	FFakeSourceControlProvider::FFakeSourceControlProvider()
		: InstanceName(*FString::Printf(
			TEXT("FakeSourceControl_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)))
	{
	}

	void FFakeSourceControlProvider::SetStateFor(const FString& LocalFilePath, FFakeSourceControlStateData InState)
	{
		InState.Filename = LocalFilePath;
		// Propagate the filename to each revision so ISourceControlRevision::GetFilename
		// returns the expected value without the caller having to set it per-entry.
		for (FFakeAssetRevisionData& Revision : InState.History)
		{
			if (Revision.Filename.IsEmpty())
			{
				Revision.Filename = LocalFilePath;
			}
		}
		StateByFile.Add(LocalFilePath, MoveTemp(InState));
	}

	TMap<ISourceControlProvider::EStatus, FString> FFakeSourceControlProvider::GetStatus() const
	{
		TMap<EStatus, FString> Status = { { EStatus::Enabled,   bIsEnabled ? TEXT("Yes") : TEXT("No") },
		                                  { EStatus::Connected, bIsEnabled ? TEXT("Yes") : TEXT("No") } };
		Status.Append(StatusResult);
		return Status;
	}

	TMap<ISourceControlProvider::EStatus, FString> FFakeSourceControlProvider::GetStatus(const FString& InPath) const
	{
		LastStatusPath = InPath;
		return GetStatus();
	}

	ECommandResult::Type FFakeSourceControlProvider::GetState(
		const TArray<FString>& InFiles,
		TArray<FSourceControlStateRef>& OutState,
		EStateCacheUsage::Type /*InStateCacheUsage*/)
	{
		OutState.Reset(InFiles.Num());
		for (const FString& File : InFiles)
		{
			const FFakeSourceControlStateData* Found = StateByFile.Find(File);
			FFakeSourceControlStateData FoundData = Found ? *Found : FFakeSourceControlStateData{};
			FoundData.Filename = File;
			OutState.Add(MakeShared<FFakeSourceControlState, ESPMode::ThreadSafe>(MoveTemp(FoundData)));
		}
		return ECommandResult::Succeeded;
	}

	TArray<FSourceControlStateRef> FFakeSourceControlProvider::GetCachedStateByPredicate(
		TFunctionRef<bool(const FSourceControlStateRef&)> Predicate) const
	{
		TArray<FSourceControlStateRef> States;
		for (const TPair<FString, FFakeSourceControlStateData>& Entry : StateByFile)
		{
			const FSourceControlStateRef State = MakeShared<FFakeSourceControlState, ESPMode::ThreadSafe>(Entry.Value);
			if (Predicate(State))
			{
				States.Add(State);
			}
		}
		return States;
	}

	void FFakeSourceControlProvider::AddChangelist(FFakeChangelistData InChangelist)
	{
		ChangelistData.Add(MoveTemp(InChangelist));
	}

	TArray<FSourceControlChangelistRef> FFakeSourceControlProvider::GetChangelists(EStateCacheUsage::Type InStateCacheUsage)
	{
		if (InStateCacheUsage == EStateCacheUsage::ForceUpdate)
		{
			bChangelistFilesLoaded = false;
		}

		TArray<FSourceControlChangelistRef> Changelists;
		for (const FFakeChangelistData& Data : ChangelistData)
		{
			Changelists.Add(MakeShared<FFakeSourceControlChangelist, ESPMode::ThreadSafe>(Data.Identifier, Data.bIsDefault));
		}
		return Changelists;
	}

	ECommandResult::Type FFakeSourceControlProvider::GetState(
		const TArray<FSourceControlChangelistRef>& InChangelists,
		TArray<FSourceControlChangelistStateRef>& OutState,
		EStateCacheUsage::Type InStateCacheUsage)
	{
		if (InStateCacheUsage == EStateCacheUsage::ForceUpdate)
		{
			bChangelistFilesLoaded = false;
		}

		OutState.Reset(InChangelists.Num());
		for (const FSourceControlChangelistRef& Changelist : InChangelists)
		{
			const FFakeChangelistData* Found = ChangelistData.FindByPredicate(
				[&Changelist](const FFakeChangelistData& Data)
				{
					return Data.Identifier == Changelist->GetIdentifier();
				});
			if (!Found)
			{
				return ECommandResult::Failed;
			}
			OutState.Add(MakeShared<FFakeSourceControlChangelistState, ESPMode::ThreadSafe>(*Found, Changelist, bChangelistFilesLoaded));
		}
		return ECommandResult::Succeeded;
	}

	ECommandResult::Type FFakeSourceControlProvider::Execute(
		const FSourceControlOperationRef& InOperation,
		FSourceControlChangelistPtr InChangelist,
		const TArray<FString>& InFiles,
		EConcurrency::Type InConcurrency,
		const FSourceControlOperationComplete& InOperationCompleteDelegate)
	{
		if (InConcurrency == EConcurrency::Asynchronous && bAsyncDispatchFails)
		{
			return ECommandResult::Failed;
		}
		if (InConcurrency == EConcurrency::Synchronous && bSyncOperationFails)
		{
			if (!FailureErrorMessages.IsEmpty())
			{
				FSourceControlResultInfo ResultInfo;
				ResultInfo.ErrorMessages = FailureErrorMessages;
				InOperation->AppendResultInfo(ResultInfo);
			}
			InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Failed);
			return ECommandResult::Failed;
		}
		if (OperationsToFail.Contains(InOperation->GetName()))
		{
			if (InOperation->GetName() == FName("Restore"))
			{
				StaticCastSharedRef<FRestore>(InOperation)->SetCheckedOut(TArray<FString>(RestoreCheckedOutFiles));
			}
			FSourceControlResultInfo ResultInfo;
			ResultInfo.ErrorMessages = FailureErrorMessages;
			InOperation->AppendResultInfo(ResultInfo);
			InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Failed);
			return ECommandResult::Failed;
		}
		if (InConcurrency == EConcurrency::Asynchronous && bAsyncOperationFailsAndDispatchFails)
		{
			InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Failed);
			return ECommandResult::Failed;
		}
		const ECommandResult::Type Outcome =
			(InConcurrency == EConcurrency::Asynchronous && bAsyncOperationFails)
			? ECommandResult::Failed
			: ECommandResult::Succeeded;
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("UpdateChangelistsStatus"))
		{
			const TSharedRef<FUpdatePendingChangelistsStatus, ESPMode::ThreadSafe> UpdateOp =
				StaticCastSharedRef<FUpdatePendingChangelistsStatus>(InOperation);
			bChangelistFilesLoaded = UpdateOp->ShouldUpdateFilesStates();
			bLastChangelistsUpdateRequestedFiles = UpdateOp->ShouldUpdateFilesStates();
			bLastChangelistsUpdateRequestedShelvedFiles = UpdateOp->ShouldUpdateShelvedFilesStates();
		}
		if (Outcome == ECommandResult::Failed && !FailureErrorMessages.IsEmpty())
		{
			FSourceControlResultInfo ResultInfo;
			ResultInfo.ErrorMessages = FailureErrorMessages;
			InOperation->AppendResultInfo(ResultInfo);
		}
		// Populate FNewChangelist with a fake handle when the op is going to be
		// reported as successful. Production providers fill this from server state
		// after the changelist is actually created; the fake just hands back an
		// FFakeSourceControlChangelist with the test-controlled identifier.
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("NewChangelist"))
		{
			TSharedRef<FNewChangelist, ESPMode::ThreadSafe> NewOp =
				StaticCastSharedRef<FNewChangelist>(InOperation);
			NewOp->SetNewChangelist(MakeShared<FFakeSourceControlChangelist, ESPMode::ThreadSafe>(
				NextChangelistIdentifier));
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("EditChangelist") && InChangelist.IsValid())
		{
			LastEditedChangelistId = InChangelist->GetIdentifier();
			LastEditedDescription =
				StaticCastSharedRef<FEditChangelist>(InOperation)->GetDescription().ToString();
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("MoveToChangelist") && InChangelist.IsValid())
		{
			LastMovedChangelistId = InChangelist->GetIdentifier();
			LastMovedFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("CheckIn"))
		{
			LastSubmittedChangelistId = InChangelist.IsValid() ? InChangelist->GetIdentifier() : FString();
			LastSubmittedDescription =
				StaticCastSharedRef<FCheckIn>(InOperation)->GetDescription().ToString();
			LastSubmittedFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("SyncPreview"))
		{
			StaticCastSharedRef<FSyncPreview>(InOperation)->SetAffectedFiles(TArray<FString>(SyncPreviewAffectedFiles));
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("MarkForAdd"))
		{
			++NumMarkForAdds;
			LastMarkedForAddFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("CheckOut"))
		{
			++NumCheckOuts;
			LastCheckedOutFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("Revert"))
		{
			++NumReverts;
			LastRevertedFiles = InFiles;
			bLastRevertWasSoft = StaticCastSharedRef<FRevert>(InOperation)->IsSoftRevert();
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("Delete"))
		{
			++NumDeletes;
			LastDeletedFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchSwitchPreview"))
		{
			StaticCastSharedRef<FBranchSwitchPreview>(InOperation)->SetAffectedFiles(BranchSwitchPreviewAffectedFiles);
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchSwitch"))
		{
			++NumBranchSwitches;
			LastSwitchedBranch = StaticCastSharedRef<FBranchSwitch>(InOperation)->GetBranch();
			LastBranchSwitchFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchMergePreview"))
		{
			StaticCastSharedRef<FBranchMergePreview>(InOperation)->SetAffectedFiles(BranchMergePreviewAffectedFiles);
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchMerge"))
		{
			++NumBranchMerges;
			LastMergedBranch = StaticCastSharedRef<FBranchMerge>(InOperation)->GetBranch();
			LastBranchMergeFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchCreate"))
		{
			++NumBranchCreates;
			LastCreatedBranchName = StaticCastSharedRef<FBranchCreate>(InOperation)->GetBranchName();
			LastBranchCreateFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchDelete"))
		{
			++NumBranchDeletes;
			LastDeletedBranch = StaticCastSharedRef<FBranchDelete>(InOperation)->GetBranch();
			LastBranchDeleteFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchRestore"))
		{
			++NumBranchRestores;
			LastRestoredBranch = StaticCastSharedRef<FBranchRestore>(InOperation)->GetBranch();
			LastBranchRestoreFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchInfo"))
		{
			const TSharedRef<FBranchInfo, ESPMode::ThreadSafe> InfoOp = StaticCastSharedRef<FBranchInfo>(InOperation);
			LastQueriedBranch = InfoOp->GetBranch();
			LastBranchInfoFiles = InFiles;
			InfoOp->SetBranchInfo(TMap<FString, FString>(BranchInfoResult));
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchPush"))
		{
			++NumBranchPushes;
			LastPushedBranch = StaticCastSharedRef<FBranchPush>(InOperation)->GetBranch();
			LastBranchPushFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("ResolveMine"))
		{
			++NumResolveMines;
			LastResolvedMineFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("ResolveTheirs"))
		{
			++NumResolveTheirs;
			LastResolvedTheirsFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("Resolve"))
		{
			++NumResolves;
			LastResolvedFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("BranchList"))
		{
			LastBranchListFiles = InFiles;
			StaticCastSharedRef<FBranchList>(InOperation)->SetBranches(TMap<FString, FString>(BranchListResult));
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("Restore"))
		{
			++NumRestores;
			LastRestoreDescription = StaticCastSharedRef<FRestore>(InOperation)->GetDescription();
			LastRestoreFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("GetSubmittedChangelists"))
		{
			const TSharedRef<FGetSubmittedChangelists, ESPMode::ThreadSafe> ListOp = StaticCastSharedRef<FGetSubmittedChangelists>(InOperation);
			LastSubmittedPaginationRevision.Reset();
			ListOp->ShouldUsePaginationRevisionOffset(LastSubmittedPaginationRevision);
			LastSubmittedPaginationLimit = -1;
			ListOp->ShouldUsePaginationLimit(LastSubmittedPaginationLimit);
			LastSubmittedChangelistsFiles = InFiles;
			for (const FString& Identifier : SubmittedChangelistIds)
			{
				ListOp->AddSubmittedChangelist(MakeShared<FFakeSourceControlChangelist, ESPMode::ThreadSafe>(Identifier));
			}
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("GetChangelistDetails"))
		{
			const TSharedRef<FGetChangelistDetails, ESPMode::ThreadSafe> DetailsOp = StaticCastSharedRef<FGetChangelistDetails>(InOperation);
			LastChangelistDetailsNumber = DetailsOp->GetChangelistNumber();
			LastChangelistDetailsFiles = InFiles;
			DetailsOp->SetChangelistDetails(TArray<TMap<FString, FString>>(ChangelistDetailsResult));
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("ResolveComplete"))
		{
			++NumResolveCompletes;
			LastResolveCompleteFiles = InFiles;
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("UpdateStatus"))
		{
			bLastUpdateStatusRequestedModifiedState = StaticCastSharedRef<FUpdateStatus>(InOperation)->ShouldUpdateModifiedState();
		}
		if (Outcome == ECommandResult::Succeeded && InOperation->GetName() == FName("Sync"))
		{
			++NumSyncs;
			LastSyncedFiles = InFiles;
			LastSyncedRevision = StaticCastSharedRef<FSync>(InOperation)->GetRevision();
		}
		InOperationCompleteDelegate.ExecuteIfBound(InOperation, Outcome);
		return ECommandResult::Succeeded;
	}

	//
	// FScopedFakeSourceControl
	//

	FScopedFakeSourceControl::FScopedFakeSourceControl()
		: Fake(MakeUnique<FFakeSourceControlProvider>())
	{
		ISourceControlModule& Module = ISourceControlModule::Get();
		PreviousProviderName = Module.GetProvider().GetName();

		IModularFeatures::Get().RegisterModularFeature(SourceControlFeatureName, Fake.Get());
		Module.SetProvider(Fake->GetName());
	}

	FScopedFakeSourceControl::~FScopedFakeSourceControl()
	{
		ISourceControlModule& Module = ISourceControlModule::Get();
		// Restore the original provider before unregistering ours — SetProvider asserts
		// if the name isn't found, so the previous provider must still be registered
		// (the default "None" provider always is; live providers stay registered for
		// the editor lifetime).
		Module.SetProvider(PreviousProviderName);
		IModularFeatures::Get().UnregisterModularFeature(SourceControlFeatureName, Fake.Get());
	}

	//
	// FScopedFakeChangelistValidation
	//

	FScopedFakeChangelistValidation::FScopedFakeChangelistValidation(EDataValidationResult InResult, TArray<FText> InErrors)
		: PreviousDelegate(ISourceControlModule::Get().GetRegisteredPreSubmitChangelistValidationEx())
		, Result(InResult)
		, Errors(MoveTemp(InErrors))
	{
		ISourceControlModule::Get().RegisterPreSubmitChangelistValidationEx(
			FSourceControlPreSubmitChangelistValidationExDelegate::CreateRaw(this, &FScopedFakeChangelistValidation::Validate));
	}

	FScopedFakeChangelistValidation::FScopedFakeChangelistValidation()
		: PreviousDelegate(ISourceControlModule::Get().GetRegisteredPreSubmitChangelistValidationEx())
	{
		ISourceControlModule::Get().UnregisterPreSubmitChangelistValidation();
	}

	FScopedFakeChangelistValidation::~FScopedFakeChangelistValidation()
	{
		ISourceControlModule::Get().RegisterPreSubmitChangelistValidationEx(PreviousDelegate);
	}

	void FScopedFakeChangelistValidation::Validate(FSourceControlChangelistPtr Changelist, FSourceControlValidationDelegateResult& OutResult)
	{
		ValidatedChangelistIds.Add(Changelist.IsValid() ? Changelist->GetIdentifier() : FString());
		bLastValidationWasSilent = OutResult.bSilent;
		OutResult.Result = Result;
		OutResult.Errors = Errors;
	}

	//
	// FScopedFakeFilesValidation
	//

	FScopedFakeFilesValidation::FScopedFakeFilesValidation(EDataValidationResult InResult, TArray<FText> InErrors, TArray<FText> InWarnings)
		: PreviousDelegate(ISourceControlModule::Get().GetRegisteredPreSubmitFilesValidationEx())
		, Result(InResult)
		, Errors(MoveTemp(InErrors))
		, Warnings(MoveTemp(InWarnings))
	{
		ISourceControlModule::Get().RegisterPreSubmitFilesValidationEx(
			FSourceControlPreSubmitFilesValidationExDelegate::CreateRaw(this, &FScopedFakeFilesValidation::Validate));
	}

	FScopedFakeFilesValidation::FScopedFakeFilesValidation()
		: PreviousDelegate(ISourceControlModule::Get().GetRegisteredPreSubmitFilesValidationEx())
	{
		ISourceControlModule::Get().UnregisterPreSubmitFilesValidation();
	}

	FScopedFakeFilesValidation::~FScopedFakeFilesValidation()
	{
		ISourceControlModule::Get().RegisterPreSubmitFilesValidationEx(PreviousDelegate);
	}

	void FScopedFakeFilesValidation::Validate(TArray<FSourceControlStateRef>& States, FSourceControlValidationDelegateResult& OutResult)
	{
		ValidatedFiles.Reset(States.Num());
		for (const FSourceControlStateRef& State : States)
		{
			ValidatedFiles.Add(State->GetFilename());
		}
		bLastValidationWasSilent = OutResult.bSilent;
		OutResult.Result = Result;
		OutResult.Errors = Errors;
		OutResult.Warnings = Warnings;
	}
}

#endif  // WITH_DEV_AUTOMATION_TESTS
