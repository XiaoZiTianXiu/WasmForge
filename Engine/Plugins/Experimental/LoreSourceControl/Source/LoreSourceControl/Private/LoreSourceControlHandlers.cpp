// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlHandlers.h"
#include "LoreSourceControlModule.h"
#include "UnsavedAssetsTrackerModule.h"
#include "LoreSourceControlPrivateOperations.h"
#include "FileHelpers.h"
#include "Framework/Docking/TabManager.h"
#include "Logging/MessageLog.h"
#include "Misc/MessageDialog.h"
#include "Misc/ScopedSlowTask.h"
#include "SourceControlWindows.h"
#include "SourceControlHelpers.h"
#include "SourceControlProviders.h"
#include "Editor.h"
#include "Engine/World.h"
#include "LoreSourceControlUtils.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlCached.h"
#include "LoreSourceControlAPI.h"
#include "LoreSourceControlPersonalBranch.h"
#include "LoreSourceControlOperations.h"
#include "UObject/Linker.h"

#define LOCTEXT_NAMESPACE "LoreSourceControlHandlers"

static FLoreSourceControlBranchPtr GetPersonalBranchFor(const FString& InRepositoryRoot, const FString& InParentBranchId)
{
	const TArray<FLoreSourceControlBranchRef>& Branches = LoreSourceControlCached::GetBranches(InRepositoryRoot);
	const FLoreSourceControlBranchRef* ParentBranch = Branches.FindByPredicate(
		[&InParentBranchId](const FLoreSourceControlBranchRef& Current)
		{
			return Current->Id == InParentBranchId;
		}
	);

	if (ParentBranch == nullptr)
	{
		// We couldn't find the original target branch
		return nullptr;
	}

	if (ParentBranch->Get().Category == ID_BranchCategory_Personal)
	{
		// The parent branch is actually a personal branch itself so we return directly
		return *ParentBranch;
	}

	const FString ParentBranchId = ParentBranch->Get().Id;
	const FString CurrentUserId = LoreSourceControlCached::GetUserId();
	const TArray<FLoreSourceControlBranchRef> ChildPersonalBranches = Branches.FilterByPredicate(
		[&ParentBranchId, &CurrentUserId](const FLoreSourceControlBranchRef& Current)
		{
			return Current->Category == ID_BranchCategory_Personal
				&& Current->Parent == ParentBranchId
				&& Current->CreatedById == CurrentUserId
				&& !Current->HeadLocal.IsEmpty()
				&& !Current->bDeletedRemote;
		}
	);

	if (ChildPersonalBranches.IsEmpty())
	{
		// No personal branch
		return nullptr;
	}

	if (ChildPersonalBranches.Num() == 1)
	{
		return ChildPersonalBranches[0];
	}

	// If there is more than one, take the most recent
	return *Algo::MaxElementBy(ChildPersonalBranches,
		[](const FLoreSourceControlBranchRef& Current)
		{
			return Current->CreatedAt;
		}
	);
}

bool LoreSourceControlHandlers::RevertAllChanges()
{
	FText Message = LOCTEXT("RevertAllModifiedFiles", "Are you sure you want to revert all local changes? By proceeding, your local changes will be discarded, and the state of your last synced revision will be restored.");
	FText Title = LOCTEXT("RevertAllModifiedFiles_Title", "Revert all local changes");

	if (!LoreSourceControlUtils::CanPromptUser() || FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Message, Title) == EAppReturnType::Yes)
	{
		const bool bPromptUserToSave = false;
		const bool bSaveMapPackages = true;
		const bool bSaveContentPackages = true;
		const bool bFastSave = false;
		const bool bNotifyNoPackagesSaved = false;
		const bool bCanBeDeclined = false;
		FEditorFileUtils::SaveDirtyPackages(bPromptUserToSave, bSaveMapPackages, bSaveContentPackages, bFastSave, bNotifyNoPackagesSaved, bCanBeDeclined);

		return FSourceControlWindows::RevertAllChangesAndReloadWorld();
	}

	return false;
}

bool LoreSourceControlHandlers::CanRevertAllChanges()
{
	if (FUnsavedAssetsTrackerModule::Get().GetUnsavedAssetNum() > 0)
	{
		return true;
	}

	if (FSourceControlWindows::CanChoosePackagesToCheckIn())
	{
		return true;
	}

	return false;
}

static bool SwitchBranchImpl(const FString& InRepositoryRoot, const FString& InTargetBranch, const FString& InTargetRevisionId)
{
	if (InRepositoryRoot.IsEmpty())
	{
		return false;
	}

	// Determine revision
	FString RevisionId;
	if (InTargetRevisionId.IsEmpty())
	{
		FString RevisionIdRemote = LoreSourceControlCached::GetBranchHeadIdRemote(InRepositoryRoot, InTargetBranch);
		FString RevisionIdLocal = LoreSourceControlCached::GetBranchHeadIdLocal(InRepositoryRoot, InTargetBranch);
		if (RevisionIdRemote.IsEmpty() || RevisionIdLocal.IsEmpty())
		{
			TSharedRef<FBranchInfo> BranchInfoOperation = ISourceControlOperation::Create<FBranchInfo>();
			BranchInfoOperation->SetBranch(InTargetBranch);

			if (FLoreSourceControlModule::Get().GetProvider().Execute(BranchInfoOperation, TArray<FString>{ InRepositoryRoot }) != ECommandResult::Succeeded)
			{
				LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
					LOCTEXT("SwitchBranchInfoFailed", "Could not execute branch switch (branch info failed)."), SNotificationItem::CS_Fail
				);
				return false;
			}
			
			RevisionIdRemote = BranchInfoOperation->GetBranchInfo().FindRef(ELoreBranchInfoKeys::HeadRemote);
			RevisionIdLocal = BranchInfoOperation->GetBranchInfo().FindRef(ELoreBranchInfoKeys::HeadLocal);
		}

		const auto ResolveRevisionNumber = [&InRepositoryRoot](const FString& InRevisionId, uint64& OutRevisionNumber) -> bool
			{
				OutRevisionNumber = LoreSourceControlCached::GetRevisionNumber(InRevisionId);
				if (OutRevisionNumber != 0 || InRevisionId.IsEmpty())
				{
					return true;
				}

				TArray<FString> DummyMessages;
				TArray<FString> DummyWarnings;
				TArray<FString> DummyErrors;

				FLoreSourceControlSnapshotPtr Description;
				if (!LoreSourceControlAPI::RunRevisionInfo(InRepositoryRoot, InRevisionId, TArray<FString>(), DummyMessages, DummyWarnings, DummyErrors, Description))
				{
					return false;
				}

				OutRevisionNumber = Description->Sequence;
				return true;
			};

		uint64 RevisionNumberRemote = 0;
		uint64 RevisionNumberLocal = 0;
		if (!ResolveRevisionNumber(RevisionIdRemote, RevisionNumberRemote) ||
			!ResolveRevisionNumber(RevisionIdLocal, RevisionNumberLocal))
		{
			LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
				LOCTEXT("SwitchBranchRevisionInfoFailed", "Could not execute branch switch (revision info failed)."), SNotificationItem::CS_Fail
			);
			return false;
		}

		// Note: This check handles unpushed revisions, but is insufficient if there is divergence on the branch.
		RevisionId = (RevisionNumberLocal > RevisionNumberRemote) ? RevisionIdLocal : RevisionIdRemote;
	}
	else
	{
		RevisionId = InTargetRevisionId;
	}

	// Preview branch switch
	TSharedRef<FBranchSwitchPreview> PreviewOperation = ISourceControlOperation::Create<FBranchSwitchPreview>();
	PreviewOperation->SetBranch(InTargetBranch);
	PreviewOperation->SetRevision(RevisionId);
	if (FLoreSourceControlModule::Get().GetProvider().Execute(PreviewOperation, TArray<FString>{ InRepositoryRoot }) != ECommandResult::Succeeded)
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("SwitchBranchPreviewFailed", "Could not execute branch switch (preview failed)."), SNotificationItem::CS_Fail
		);
		return false;
	}

	// Gather affected files
	const TArray<FString>& AffectedFiles = PreviewOperation->GetAffectedFiles();

	// Perform branch switch
	auto SwitchBranchOperation =
		[&InRepositoryRoot, &InTargetBranch, &RevisionId](const TArray<FString>& /* InFilenames */) -> bool
		{
			TSharedRef<FBranchSwitch> Operation = ISourceControlOperation::Create<FBranchSwitch>();
			Operation->SetBranch(InTargetBranch);
			Operation->SetRevision(RevisionId);
			return (FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }) == ECommandResult::Succeeded);
		};

	if (!SourceControlHelpers::ApplyOperationAndReloadPackages(AffectedFiles, SwitchBranchOperation, /*bReloadWorld=*/true, /*bInteractive=*/false))
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("SwitchBranchFailed", "Could not execute branch switch."), SNotificationItem::CS_Fail
		);
		return false;
	}

	return true;
}

bool LoreSourceControlHandlers::SwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, const FString& InTargetRevisionId)
{
#if URCV2_ANALYTICS
	const FDateTime Start = FDateTime::UtcNow();
#endif

	const bool bResult = SwitchBranchImpl(InRepositoryRoot, InTargetBranch, InTargetRevisionId);

#if URCV2_ANALYTICS
	const FTimespan Taken = FDateTime::UtcNow() - Start;

	const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
	if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
	{
		const float Seconds = static_cast<float>(Taken.GetTotalSeconds());

		TArray<FAnalyticsEventAttribute> Attributes;
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Switch")));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Result"), bResult));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Duration.Seconds"), Seconds));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Environment"), FLoreSourceControlModule::Get().GetBackendEnvironment()));

		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.RevisionControl.Branch"),
			Attributes
		);
	}
#endif

	return bResult;
}

bool LoreSourceControlHandlers::BackupAndSwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, const FString& InTargetRevisionId)
{
	FString TargetBranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot, InTargetBranch);
	FString TargetRevisionId = InTargetRevisionId;

	bool bIsPersonal = false;

	const FLoreSourceControlBranchPtr PersonalBranch = GetPersonalBranchFor(InRepositoryRoot, TargetBranchId);
	if (PersonalBranch.IsValid())
	{
		bIsPersonal = true;
		TargetBranchId = PersonalBranch->Id;
		TargetRevisionId = FString();
	}

	FText ErrorMessage;
	if (!CanSwitchBranch(InRepositoryRoot, TargetBranchId, bIsPersonal, &ErrorMessage))
	{
		DisplaySourceControlOperationNotification(ErrorMessage, SNotificationItem::CS_None);
		return false;
	}

	if (BackupLocalChanges(/*bInInteractive*/true))
	{
		// Perform branch switch
		return SwitchBranch(InRepositoryRoot, TargetBranchId, TargetRevisionId);
	}
	return false;
}

bool LoreSourceControlHandlers::CanSwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, bool bConsiderPersonalBranches, FText* OutErrorMessage /* = nullptr*/)
{
	const FLoreSourceControlProvider& SourceControlProvider = FLoreSourceControlModule::Get().GetProvider();

	auto NotValid = [&OutErrorMessage](const FText& InErrorMessage) -> bool
		{
			if (OutErrorMessage != nullptr)
			{
				*OutErrorMessage = InErrorMessage;
			}
			return false;
		};

	if (InRepositoryRoot.IsEmpty())
	{
		return NotValid(LOCTEXT("CanSwitchBranchNoProjectRoot", "Not in valid Revision Control project."));
	}

	const FString LocalBranchId = LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);
	const FString LocalBranchName = LoreSourceControlCached::GetBranchName(InRepositoryRoot, LocalBranchId);
	if (LocalBranchId.IsEmpty())
	{
		return NotValid(LOCTEXT("CanSwitchBranchNoBranch", "Current or target branch don't exist."));
	}

	const FString TargetBranch = InTargetBranch;
	const FString TargetBranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot, TargetBranch);
	const FString TargetBranchName = LoreSourceControlCached::GetBranchName(InRepositoryRoot, InTargetBranch);
	if (TargetBranch.IsEmpty() || TargetBranchId.IsEmpty())
	{
		return NotValid(LOCTEXT("CanSwitchBranchNoBranch", "Current or target branch don't exist."));
	}

	// A branch can be archived by someone else while we are synced to it, so archived branches stay valid switch targets.
	const TArray<FLoreSourceControlBranchRef>& Branches = LoreSourceControlCached::GetBranches(InRepositoryRoot);
	const bool bTargetBranchFound = Branches.FindByPredicate([&TargetBranchId](const FLoreSourceControlBranchRef& InBranch) { return InBranch->Id == TargetBranchId; }) != nullptr;
	if (!bTargetBranchFound)
	{
		return NotValid(LOCTEXT("CanSwitchBranchUnknownBranch", "Target branch doesn't exist."));
	}

	// Check for same branch
	if (bConsiderPersonalBranches)
	{
		// We want to treat personal and parent branch as different branches
		// to allow switch from personal -> its own parent branch
		const FString& BranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot);
		if (TargetBranchId == BranchId)
		{
			return NotValid(LOCTEXT("CanSwitchBranchSameBranch", "Can't switch to same branch."));
		}
	}
	else
	{
		// We want to treat personal and its parent branch as the same,
		// so this includes the case for: personal branch -> its own parent branch
		if (TargetBranchId == LocalBranchId)
		{
			return NotValid(LOCTEXT("CanSwitchBranchSameBranch", "Can't switch to same branch."));
		}
	}

	// Check for conflict
	const int32 NumConflicts = SourceControlProvider.GetNumConflictsRemaining();
	if (NumConflicts > 0)
	{
		return NotValid(LOCTEXT("CanSwitchBranchConflict", "Can't switch branch while there is a pending conflict."));
	}

	return true;
}

bool LoreSourceControlHandlers::CanSwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, FText* OutErrorMessage  /* = nullptr*/)
{
	return CanSwitchBranch(InRepositoryRoot, InTargetBranch, false, OutErrorMessage);
}

bool LoreSourceControlHandlers::CanMergeBranch(const FString& InRepositoryRoot, const FString* InMergingBranch, FText* OutErrorMessage /* = nullptr*/)
{
	const FLoreSourceControlProvider& SourceControlProvider = FLoreSourceControlModule::Get().GetProvider();

	auto NotValid = [&OutErrorMessage](const FText& InErrorMessage) -> bool
		{
			if (OutErrorMessage != nullptr)
			{
				*OutErrorMessage = InErrorMessage;
			}
			return false;
		};

	if (InRepositoryRoot.IsEmpty())
	{
		return NotValid(LOCTEXT("CanMergeBranchNoProjectRoot", "Not in valid Revision Control project."));
	}

	if (InMergingBranch != nullptr)
	{
		const FString& LocalBranchId = LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);
		const FString& LocalBranchName = LoreSourceControlCached::GetBranchName(InRepositoryRoot, LocalBranchId);
		if (LocalBranchId.IsEmpty())
		{
			return NotValid(LOCTEXT("CanMergeBranchNoBranch", "Current or merging branch don't exist."));
		}

		const FString MergingBranch = *InMergingBranch;
		const FString MergingBranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot, MergingBranch);
		const FString MergingBranchName = LoreSourceControlCached::GetBranchName(InRepositoryRoot, MergingBranchId);
		if (MergingBranch.IsEmpty() || MergingBranchId.IsEmpty())
		{
			return NotValid(LOCTEXT("CanMergeBranchNoBranch", "Current or merging branch don't exist."));
		}

		// Check for same branch
		// We want to treat personal and its parent branch as the same,
		// so this includes the case for: personal branch <-> its own parent branch
		if (MergingBranchId == LocalBranchId)
		{
			return NotValid(LOCTEXT("CanMergeBranchSameBranch", "Can't merge to same branch."));
		}
	}

	// Check for conflict
	const int32 NumConflicts = SourceControlProvider.GetNumConflictsRemaining();
	if (NumConflicts > 0)
	{
		return NotValid(LOCTEXT("CanMergeBranchConflict", "Can't merge branch while there is a pending conflict."));
	}

	return true;
}

static bool MergeBranchImpl(const FString& InRepositoryRoot, const FString& InMergingBranch)
{
	if (InRepositoryRoot.IsEmpty())
	{
		return false;
	}

	// Preview branch merge
	TSharedRef<FBranchMergePreview> PreviewOperation = ISourceControlOperation::Create<FBranchMergePreview>();
	PreviewOperation->SetBranch(InMergingBranch);

	if (FLoreSourceControlModule::Get().GetProvider().Execute(PreviewOperation, TArray<FString>{ InRepositoryRoot }) != ECommandResult::Succeeded)
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("MergeBranchPreviewFailed", "Could not execute branch merge preview."), SNotificationItem::CS_Fail
		);
		return false;
	}

	// Check if there was anything to merge.
	const TArray<FString>& AffectedFiles = PreviewOperation->GetAffectedFiles();
	if (AffectedFiles.IsEmpty())
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("MergeBranchUnnecessary", "Could not find any changes to merge."), SNotificationItem::CS_None
		);
		return false;
	}

	// Perform branch merge
	auto MergeBranchOperation =
		[&InRepositoryRoot, &InMergingBranch](const TArray<FString>& /* InFilenames */) -> bool
		{
			TSharedRef<FBranchMerge> Operation = ISourceControlOperation::Create<FBranchMerge>();
			Operation->SetBranch(InMergingBranch);
			return (FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }) == ECommandResult::Succeeded);
		};

	if (!SourceControlHelpers::ApplyOperationAndReloadPackages(AffectedFiles, MergeBranchOperation, /*bReloadWorld=*/true, /*bInteractive=*/false))
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("MergeBranchFailed", "Could not execute branch merge."), SNotificationItem::CS_Fail
		);
		return false;
	}

	return true;
}

bool LoreSourceControlHandlers::MergeBranch(const FString& InRepositoryRoot, const FString& InMergingBranch)
{
#if URCV2_ANALYTICS
	const FDateTime Start = FDateTime::UtcNow();
#endif

	const bool bResult = MergeBranchImpl(InRepositoryRoot, InMergingBranch);

#if URCV2_ANALYTICS
	const FTimespan Taken = FDateTime::UtcNow() - Start;

	const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
	if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
	{
		const float Seconds = static_cast<float>(Taken.GetTotalSeconds());

		TArray<FAnalyticsEventAttribute> Attributes;
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Merge")));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Result"), bResult));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Duration.Seconds"), Seconds));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Environment"), FLoreSourceControlModule::Get().GetBackendEnvironment()));

		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.RevisionControl.Branch"),
			Attributes
		);
	}
#endif

	return bResult;
}

bool LoreSourceControlHandlers::CanCreateBranch(const FString& InRepositoryRoot, FText* OutErrorMessage /* = nullptr*/)
{
	if (InRepositoryRoot.IsEmpty())
	{
		if (OutErrorMessage != nullptr)
		{
			*OutErrorMessage = NSLOCTEXT("LoreSourceControlHandlers", "CanCreateBranchNoProjectRoot", "Not in valid Revision Control project.");
		}
		return false;
	}

	// We have pending conflicts.
	const int32 NumConflicts = FLoreSourceControlModule::Get().GetProvider().GetNumConflictsRemaining();
	if (NumConflicts > 0)
	{
		if (OutErrorMessage != nullptr)
		{
			*OutErrorMessage = NSLOCTEXT("LoreSourceControlHandlers", "CanCreateBranchConflict", "Can't create branch while there is a pending conflict.");
		}
		return false;
	}

	// We have changes that are not checked in yet.
	if (LoreSourceControlCached::GetLocalFileChanges(InRepositoryRoot) > 0)
	{
		if (OutErrorMessage != nullptr)
		{
			*OutErrorMessage = NSLOCTEXT("LoreSourceControlHandlers", "CanCreateBranchPendingChanges", "Can't create branch if there are changes left to check-in.");
		}
		return false;
	}

	return true;
}

static bool CreateBranchImpl(const FString& InRepositoryRoot, const FString& InBranchName, const FString& InParentBranchId)
{
	if (InRepositoryRoot.IsEmpty())
	{
		return false;
	}

	FString PreviousBranchId;

	// Switch to parent branch if we are in a personal one
	if (LoreSourceControlPersonalBranch::IsActive(InRepositoryRoot))
	{
		// We are in a personal branch, switch to parent branch and create the new one from there
		PreviousBranchId = LoreSourceControlCached::GetBranchId(InRepositoryRoot);

		const FString ParentBranchId = LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);

		FText ErrorMessage;
		if (!LoreSourceControlHandlers::CanSwitchBranch(InRepositoryRoot, ParentBranchId, /*bConsiderPersonalBranches*/true, &ErrorMessage))
		{
			const FText DefaultMessage = LOCTEXT("SwitchParentBranchCantSwitch", "Could not create new branch: {0}");
			LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
				FText::Format(DefaultMessage, ErrorMessage), SNotificationItem::CS_Fail
			);
			return false;
		}
		if (!LoreSourceControlHandlers::SwitchBranch(InRepositoryRoot, ParentBranchId))
		{
			LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
				LOCTEXT("SwitchParentBranchError", "Could not create new branch. See logs for details."), SNotificationItem::CS_Fail
			);
			return false;
		}
	}

	// Create new branch
	TSharedRef<FBranchCreate> Operation = ISourceControlOperation::Create<FBranchCreate>();
	Operation->SetBranchName(InBranchName);

	const ECommandResult::Type CreateResult = FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Synchronous);
	if (CreateResult != ECommandResult::Succeeded)
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("CreateBranchError", "Could not create new branch."), SNotificationItem::CS_Fail
		);

		if (PreviousBranchId.Len() > 0)
		{
			LoreSourceControlHandlers::SwitchBranch(InRepositoryRoot, PreviousBranchId);
		}

		return false;
	}

	return true;
}

bool LoreSourceControlHandlers::CreateBranch(const FString& InRepositoryRoot, const FString& InBranchName, const FString& InParentBranchId)
{
#if URCV2_ANALYTICS
	const FDateTime Start = FDateTime::UtcNow();
#endif

	const bool bResult = CreateBranchImpl(InRepositoryRoot, InBranchName, InParentBranchId);

#if URCV2_ANALYTICS
	const FTimespan Taken = FDateTime::UtcNow() - Start;

	const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
	if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
	{
		const float Seconds = static_cast<float>(Taken.GetTotalSeconds());

		TArray<FAnalyticsEventAttribute> Attributes;
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Create")));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Result"), bResult));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Duration.Seconds"), Seconds));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Environment"), FLoreSourceControlModule::Get().GetBackendEnvironment()));

		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.RevisionControl.Branch"),
			Attributes
		);
	}
#endif

	return bResult;
}

void LoreSourceControlHandlers::DisplaySourceControlOperationNotification(const FText& Message, SNotificationItem::ECompletionState CompletionState)
{
	if (Message.IsEmpty())
	{
		return;
	}

	FNotificationInfo NotificationInfo(Message);
	NotificationInfo.ExpireDuration = 10.0f;
	NotificationInfo.Hyperlink = FSimpleDelegate::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(FName("OutputLog")); });
	NotificationInfo.HyperlinkText = NSLOCTEXT("SourceControlChangelist", "ShowOutputLogHyperlink", "Show Output Log");

	FMessageLog("SourceControl").Message(CompletionState == SNotificationItem::ECompletionState::CS_Fail ? EMessageSeverity::Error : EMessageSeverity::Info, NotificationInfo.Text.Get());

	FSlateNotificationManager::Get().AddNotification(NotificationInfo)->SetCompletionState(CompletionState);
}

bool LoreSourceControlHandlers::CanBackupLocalChanges()
{
	if (FUnsavedAssetsTrackerModule::Get().GetUnsavedAssetNum() > 0)
	{
		return true;
	}

	const int32 NumSavesUpcoming = FLoreSourceControlModule::Get().GetProvider().GetNumSavesUpcoming();
	if (NumSavesUpcoming > 0)
	{
		return true;
	}

	return false;
}

bool LoreSourceControlHandlers::BackupLocalChanges(bool bInInteractive)
{
	// Ask to save dirty packages
	bool bThereWereDirtyPackages = false;
	const bool bPromptUserToSave = bInInteractive && LoreSourceControlUtils::CanPromptUser();
	const bool bSaveMapPackages = true;
	const bool bSaveContentPackages = true;
	const bool bFastSave = false;
	const bool bNotifyNoPackagesSaved = false;
	const bool bCanBeDeclined = false;
	const bool bSaveSucceeded = FEditorFileUtils::SaveDirtyPackages(bPromptUserToSave, bSaveMapPackages, bSaveContentPackages, bFastSave, bNotifyNoPackagesSaved, bCanBeDeclined, &bThereWereDirtyPackages);
	if (!bSaveSucceeded)
	{
		DisplaySourceControlOperationNotification(
			LOCTEXT("SaveFailed", "Modified files not saved."),
			SNotificationItem::CS_None
		);
		return false;
	}

	// Back up pending changes
	const TArray<FString> SavesUpcoming = FLoreSourceControlModule::Get().GetProvider().GetCachedSavesUpcoming();
	if (SavesUpcoming.Num() > 0)
	{
		TSharedRef<FSave> SaveOperation = ISourceControlOperation::Create<FSave>();
		if (!FLoreSourceControlModule::Get().GetProvider().Execute(SaveOperation, SavesUpcoming))
		{
			DisplaySourceControlOperationNotification(
				LOCTEXT("BackupFailed", "Could not save modified files to source control."),
				SNotificationItem::CS_Fail
			);
			return false;
		}

		// Remove them from the upcoming saves cache
		FLoreSourceControlModule::Get().GetProvider().UpdateSavesCache(TArray<FString>(), SavesUpcoming);
	}

	return true;
}

bool LoreSourceControlHandlers::CanArchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId, FText* OutErrorMessage)
{
	auto NotValid = [&OutErrorMessage](const FText& InErrorMessage) -> bool
	{
		if (OutErrorMessage != nullptr)
		{
			*OutErrorMessage = InErrorMessage;
		}
		return false;
	};

	if (InRepositoryRoot.IsEmpty())
	{
		return NotValid(LOCTEXT("CanArchiveBranchNoProjectRoot", "Not in valid Revision Control project."));
	}

	if (LoreSourceControlCached::GetBranchCategory(InRepositoryRoot, InTargetBranchId) == ID_BranchCategory_Personal)
	{
		// Can't archive if the personal branch is from another user.
		if (LoreSourceControlCached::GetBranchCreator(InRepositoryRoot, InTargetBranchId) != LoreSourceControlCached::GetUserId())
		{
			return NotValid(LOCTEXT("CanArchiveBranchPersonalNotOwned", "Can't archive a personal branch owned by another user."));
		}

		// Can't archive if the personal branch is in use.
		if (InTargetBranchId == LoreSourceControlCached::GetBranchId(InRepositoryRoot))
		{
			return NotValid(LOCTEXT("CanArchiveBranchPersonalIsCurrent", "Can't archive the personal branch you are currently on."));
		}
	}
	else
	{
		// Can't archive if the branch is in use.
		const FString& LocalBranchId = LoreSourceControlCached::GetLocalBranchId(InRepositoryRoot);
		if (InTargetBranchId == LocalBranchId)
		{
			return NotValid(LOCTEXT("CanArchiveBranchIsCurrent", "Can't archive the currently synced branch."));
		}

		// Can't archive if there is a personal branch with pending changes related to this branch.
		if (GetPersonalBranchFor(InRepositoryRoot, InTargetBranchId).IsValid())
		{
			return NotValid(LOCTEXT("CanArchiveBranchPersonalPending", "Can't archive a branch if there are pending changes."));
		}
	}

	return true;
}

static bool ArchiveBranchImpl(const FString& InRepositoryRoot, const FString& InTargetBranchId)
{
	FText ErrorMessage;
	if (!LoreSourceControlHandlers::CanArchiveBranch(InRepositoryRoot, InTargetBranchId, &ErrorMessage))
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(ErrorMessage, SNotificationItem::CS_None);
		return false;
	}

	FLoreSourceControlProvider& SourceControlProvider = FLoreSourceControlModule::Get().GetProvider();
	TSharedRef<FBranchDelete> Operation = ISourceControlOperation::Create<FBranchDelete>();
	Operation->SetBranch(InTargetBranchId);
	if (SourceControlProvider.Execute(Operation, TArray<FString>{ InRepositoryRoot }) != ECommandResult::Succeeded)
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("ArchiveBranchError", "Could not archive the branch."), SNotificationItem::CS_Fail
		);
		return false;
	}

	return true;
}

bool LoreSourceControlHandlers::ArchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId)
{
#if URCV2_ANALYTICS
	const FDateTime Start = FDateTime::UtcNow();
#endif

	const bool bResult = ArchiveBranchImpl(InRepositoryRoot, InTargetBranchId);

#if URCV2_ANALYTICS
	const FTimespan Taken = FDateTime::UtcNow() - Start;

	const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
	if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
	{
		const float Seconds = static_cast<float>(Taken.GetTotalSeconds());

		TArray<FAnalyticsEventAttribute> Attributes;
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Archive")));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Result"), bResult));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Duration.Seconds"), Seconds));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Environment"), FLoreSourceControlModule::Get().GetBackendEnvironment()));

		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.RevisionControl.Branch"),
			Attributes
		);
	}
#endif

	return bResult;
}

bool LoreSourceControlHandlers::CanUnarchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId, FText* OutErrorMessage)
{
	auto NotValid = [&OutErrorMessage](const FText& InErrorMessage) -> bool
	{
		if (OutErrorMessage != nullptr)
		{
			*OutErrorMessage = InErrorMessage;
		}
		return false;
	};

	if (InRepositoryRoot.IsEmpty())
	{
		return NotValid(LOCTEXT("CanUnarchiveBranchNoProjectRoot", "Not in valid Revision Control project."));
	}

	if (InTargetBranchId.IsEmpty())
	{
		return NotValid(LOCTEXT("CanUnarchiveBranchNoBranch", "Target branch doesn't exist."));
	}

	// Can't restore a personal branch.
	if (LoreSourceControlCached::GetBranchCategory(InRepositoryRoot, InTargetBranchId) == ID_BranchCategory_Personal)
	{
		return NotValid(LOCTEXT("CanUnarchiveBranchPersonal", "Can't restore a personal branch."));
	}

	return true;
}

static bool UnarchiveBranchImpl(const FString& InRepositoryRoot, const FString& InTargetBranchId)
{
	FText ErrorMessage;
	if (!LoreSourceControlHandlers::CanUnarchiveBranch(InRepositoryRoot, InTargetBranchId, &ErrorMessage))
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(ErrorMessage, SNotificationItem::CS_None);
		return false;
	}

	FLoreSourceControlProvider& SourceControlProvider = FLoreSourceControlModule::Get().GetProvider();
	TSharedRef<FBranchRestore> Operation = ISourceControlOperation::Create<FBranchRestore>();
	Operation->SetBranch(InTargetBranchId);
	const ECommandResult::Type UnarchiveResult = SourceControlProvider.Execute(Operation, TArray<FString>{ InRepositoryRoot });
	const bool bResult = UnarchiveResult == ECommandResult::Succeeded;

	if (!bResult)
	{
		LoreSourceControlHandlers::DisplaySourceControlOperationNotification(
			LOCTEXT("UnarchiveBranchError", "Could not restore the branch."), SNotificationItem::CS_Fail
		);
	}

	return bResult;
}

bool LoreSourceControlHandlers::UnarchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId)
{
#if URCV2_ANALYTICS
	const FDateTime Start = FDateTime::UtcNow();
#endif

	const bool bResult = UnarchiveBranchImpl(InRepositoryRoot, InTargetBranchId);

#if URCV2_ANALYTICS
	const FTimespan Taken = FDateTime::UtcNow() - Start;

	const bool bDebuggerPresent = FPlatformMisc::IsDebuggerPresent();
	if (FEngineAnalytics::IsAvailable() && !bDebuggerPresent)
	{
		const float Seconds = static_cast<float>(Taken.GetTotalSeconds());

		TArray<FAnalyticsEventAttribute> Attributes;
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Name"), TEXT("Unarchive")));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Result"), bResult));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("SourceControlProvider"), SourceControlProviders::GetLoreProviderName()));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Duration.Seconds"), Seconds));
		Attributes.Add(FAnalyticsEventAttribute(TEXT("Environment"), FLoreSourceControlModule::Get().GetBackendEnvironment()));

		FEngineAnalytics::GetProvider().RecordEvent(
			TEXT("Editor.Usage.RevisionControl.Branch"),
			Attributes
		);
	}
#endif

	return bResult;
}

#undef LOCTEXT_NAMESPACE