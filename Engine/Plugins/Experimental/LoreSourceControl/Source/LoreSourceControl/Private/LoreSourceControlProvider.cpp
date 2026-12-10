// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlProvider.h"
#include "LoreSourceControlCommand.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlState.h"
#include "LoreSourceControlCVars.h"
#include "LoreSourceControlPublicOperations.h"
#include "LoreSourceControlPrivateOperations.h"
#include "LoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlBranchHistoryController.h"
#include "LoreSourceControlConflictResolutionController.h"
#include "LoreSourceControlAPI.h"
#include "LoreSourceControlUtils.h"
#include "LoreSourceControlTasks.h"
#include "LoreSourceControlCached.h"
#include "LoreSourceControlOperations.h"
#include "LoreSourceControlTEDS.h"
#include "LoreSourceControlPersonalBranch.h"
#include "SourceControlOperations.h"
#include "SourceControlProviders.h"
#include "SourceControlHelpers.h"
#include "SourceControlWindows.h"
#include "ISourceControlModule.h"
#include "Internationalization/TextKey.h"
#include "Framework/Application/SlateApplication.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Logging/MessageLog.h"
#include "UObject/Package.h"
#include "UObject/ObjectSaveContext.h"
#include "Widgets/SWindow.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Dialogs/Dialogs.h"
#include "Misc/QueuedThreadPool.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Algo/AnyOf.h"
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Algo/ForEach.h"
#include "HAL/FileManager.h"

#if SOURCE_CONTROL_WITH_SLATE
#include "SLoreSourceControlSettings.h"
#endif

#define LOCTEXT_NAMESPACE "LoreSourceControlProvider"

namespace EConflictResults
{

enum Type
{
	CONFLICT_CANCEL,	// Do nothing.
	CONFLICT_FOCUS,		// Focus on the conflict panel.
};

}

namespace
{

static bool gOptimizeUpdateStatus = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeUpdateStatus(
	TEXT("Lore.Optimize.UpdateStatus"),
	gOptimizeUpdateStatus,
	TEXT("Enables optimization for unnecessary update status operations."));

static bool gOptimizeAsynchronousSave = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeAsynchronousSave(
	TEXT("Lore.Optimize.AsynchronousSave"),
	gOptimizeAsynchronousSave,
	TEXT("Enables optimization for asynchronous save operations."));

static bool gOptimizePrefetchUnchanged = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizePrefetchUnchanged(
	TEXT("Lore.Optimize.PrefetchUnchanged"),
	gOptimizePrefetchUnchanged,
	TEXT("Enables optimization for prefetching unchanged files into the cache."));

static bool gOptimizeSoftRevertOnDelete = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeSoftRevertOnDelete(
	TEXT("Lore.Optimize.SoftRevertOnDelete"),
	gOptimizeSoftRevertOnDelete,
	TEXT("Enables optimization for using soft revert on delete."));

}

namespace
{
	TOptional<bool> PreviousDisplaySyncStatus;
	TOptional<bool> PreviousDisplayCheckInStatus;
	TOptional<bool> PreviousEnableWorldReload;
	TOptional<bool> PreviousRevertEnableFromSceneOutliner;
	TOptional<bool> PreviousRevertEnableFromSubmitWidget;
	TOptional<bool> PreviousRevertUnsavedEnable;
}

static EConflictResults::Type ShowConflictDialog(FLoreSourceControlProvider* InLoreSourceControlProvider, FLoreSourceControlCommand& InCommand)
{
	bool bSync = (InCommand.Operation->GetName() == TEXT("Sync"));
	bool bCheckIn = (InCommand.Operation->GetName() == TEXT("CheckIn"));
	bool bBranchMerge = (InCommand.Operation->GetName() == TEXT("BranchMerge"));

	if (bSync || bBranchMerge)
	{
		// FSync conflicts are post-SYNC conflicts.
		// FBranchMerge conflicts are post-MERGE conflicts.
		// eg: you've synced or merged files that have local modifications as well, entering conflict resolution.

		if (LoreSourceControlUtils::CanPromptUser())
		{
			const FText Title = LOCTEXT("ConflictWarningModal_Title", "Conflicting Changes");
			const FText Message = LOCTEXT("ConflictWarningModal_Message", "Some of your changes conflict with the latest revision.\n\nTo continue, please review the conflicts and decide which changes you want to keep.");

			FSuppressableWarningDialog::FSetupInfo Info(Message, Title, "Lore_ConflictWarningModal");
			Info.ConfirmText = LOCTEXT("ConflictWarningModal_Yes", "Review Conflicts");
			Info.CancelText = LOCTEXT("ConflictWarningModal_No", "Cancel");
			Info.CheckBoxText = LOCTEXT("ConflictWarningModal_CheckBoxText", "Don't show this again");

			FSuppressableWarningDialog ConflictWarning(Info);
			if (ConflictWarning.ShowModal() != FSuppressableWarningDialog::Cancel)
			{
				// Redirect the user to the conflict panel.
				return EConflictResults::CONFLICT_FOCUS;
			}
			else
			{
				return EConflictResults::CONFLICT_CANCEL;
			}
		}
	}
	
	if (bCheckIn)
	{
		// FCheck-in conflicts are ACQUIRE conflicts.
		// eg: you're attempting to check-in files that are acquired by other users and not by you.

		TArray<FString> ConflictFiles;

		if (InCommand.Files.Num() > 0)
		{
			TArray<FSourceControlStateRef> States;
			InLoreSourceControlProvider->GetState(InCommand.Files, States, EStateCacheUsage::Use);

			for (const FSourceControlStateRef& StateRef : States)
			{
				const bool bChangedByYou = StateRef->IsAdded() || StateRef->IsModified() || StateRef->IsDeleted() || StateRef->IsConflicted();
				const bool bLockedByOther = StateRef->IsCheckedOutOther();

				if (bChangedByYou && bLockedByOther)
				{
					ConflictFiles.Add(StateRef->GetFilename());
				}
			}
		}
		else
		{
			InLoreSourceControlProvider->GetCachedStateByPredicate(
				[&ConflictFiles](const FSourceControlStateRef& StateRef)
				{
					const bool bChangedByYou = StateRef->IsAdded() || StateRef->IsModified() || StateRef->IsDeleted() || StateRef->IsConflicted();
					const bool bLockedByOther = StateRef->IsCheckedOutOther();

					if (bChangedByYou && bLockedByOther)
					{
						ConflictFiles.Add(StateRef->GetFilename());
					}

					return false;
				}
			);
		}

		ensure(ConflictFiles.Num() > 0);

		if (LoreSourceControlUtils::CanPromptUser())
		{
			FSourceControlWindows::FCheckedOutSetupInfo SetupInfo;
			SetupInfo.TitleText = LOCTEXT("AcquireConflictTitle", "Check-In Failed: Assets Already Checked Out");
			SetupInfo.MessageText = LOCTEXT("AcquireConflictText", "You made changes to the following assets that are checked out by someone else. To resolve this issue:\r\n\r\n"
				"\t<RichTextBlock.BoldHighlight>1</>. Ask your teammate to check in their changes.\r\n"
				"\t<RichTextBlock.BoldHighlight>2</>. Sync to the latest revision. This will produce conflicts between your local changes and the changes made by your teammate.\r\n"
				"\t<RichTextBlock.BoldHighlight>3</>. Resolve the conflicts.\r\n"
				"\t<RichTextBlock.BoldHighlight>4</>. Check in your changes.\r\n\r\n"
				"<RichTextBlock.BoldHighlight>Tip</>: To avoid conflicts in the future, always sync to the latest version and check out assets before you start making changes.");
			SetupInfo.CloseText = LOCTEXT("CloseButton", "Close");

			FSourceControlWindows::PromptForCheckedOut(/*bUseSourceControlStateCache=*/true, ConflictFiles, SetupInfo);
		}

		UE_LOGF(LogSourceControl, Warning, "Check-in failed: files changed locally are checked out by someone else: %ls", *FString::Join(ConflictFiles, TEXT(", ")));
	}

	return EConflictResults::CONFLICT_CANCEL;
}

static bool CheckLoreProject()
{
	const FString SourceControlDir = FPaths::ConvertRelativePathToFull(LoreSourceControlUtils::GetSourceControlProjectDir());
	const FString SourceControlRoot = LoreSourceControlUtils::FindRepositoryRoot(SourceControlDir);

	return !SourceControlRoot.IsEmpty();
	
}

static FString GetSourceControlProjectDir()
{
	// If running a commandlet, the custom project root could be passed on the command line.
	if (IsRunningCommandlet())
	{
		FString ProjectDir;
		if (FParse::Value(FCommandLine::Get(), TEXT("-ValkyrieProject="), ProjectDir))
		{
			return FPaths::ConvertRelativePathToFull(ProjectDir);
		}
	}

	// If there are custom projects, this will return the project root of the main project.
	// Otherwise, it will return the UE default project dir.
	return FPaths::ConvertRelativePathToFull(ISourceControlModule::Get().GetSourceControlProjectDir());
}

static TArray<FSourceControlProjectInfo> GetSourceControlProjects()
{
	return ISourceControlModule::Get().GetCustomProjects();
}

static FString GetCommandError(const FLoreSourceControlCommand& InCommand)
{
	if (InCommand.Operation->GetName() == "Connect")
	{
		// The Connect operation has a custom 'SetErrorText / GetErrorText' field.

		TSharedRef<FConnect, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FConnect>(InCommand.Operation);

		const FText& ErrorText = Operation->GetErrorText();
		if (!ErrorText.IsEmpty())
		{
			return ErrorText.ToString();
		}
	}

	if (InCommand.ErrorMessages.Num() > 0)
	{
		// Generic path.

		return InCommand.ErrorMessages[0];
	}

	return FString();
}

static void PrefetchCrawlDirectory(const FString& InDirectory, TArray<FString>& InOutFiles)
{
	IFileManager::Get().IterateDirectory(*InDirectory,
		[&InOutFiles](const TCHAR* InFileNameOrDirectory, bool bInIsDirectory) -> bool
		{
			if (bInIsDirectory)
			{
				// Skip Lore source-control data dirs - not relevant for the StateCache.
				const FString DirName = FPaths::GetCleanFilename(InFileNameOrDirectory);
				if (DirName == TEXT(".urc") || DirName == TEXT(".lore"))
				{
					return true;
				}
				PrefetchCrawlDirectory(InFileNameOrDirectory, InOutFiles);
			}
			else
			{
				InOutFiles.Emplace(InFileNameOrDirectory);
			}

			return true;
		}
	);
}

void FLoreSourceControlProvider::Init(bool bForceConnection)
{
	LoreSourceControlCached::Reset();
	LoreSourceControlUtils::Reset();

	UpdateCVars(true);
	UpdateSourceControlProjects();

	bLoreProjectFound = CheckLoreProject();
	bLoreServerMaintenance = false;
	bLoreLoggedIn = false;
	bLorePrefetched = false;
	bContentChanged = true;

	PushScheduled.Empty();
	SaveScheduled.Empty();
	InitialStatusScheduled.Empty();
	InitialStatusPerformed.Empty();

	RegisterHandlers();
}

void FLoreSourceControlProvider::Close()
{
	UnregisterHandlers();

	// Make sure pending commands are finished as FLoreSourceControlModule::Get() is accessed from
	// worker threads. If we leave any pending commands around this could cause crashes on module unloading.
	WaitUntilIdle();

	// Wait until file locks on unchanged files are released.
	WaitUntilUnchangedLocksReleased();

	// Wait until all changes on personal branch are backed up.
	WaitUntilBackedUp();

	// Make sure the prefetch future is done.
	WaitUntilAsynchronousPrefetchCompleted();

	FLoreSourceControlModule::Get().GetCheckoutStatusCache().Destroy(/*LoreRepositoryRoot=*/FString());
	FLoreSourceControlModule::Get().GetClientInfo().Reset();

	SavesUpcoming.Empty();
	ConflictsUpcoming.Empty();
	ConflictsRemaining.Empty();
	StateCache.Empty();

	bContentChanged = false;

	bLorePrefetched = false;
	bLoreLoggedIn = false;
	bLoreServerMaintenance = false;
	bLoreProjectFound = false;

	UpdateCVars(false);

	LoreSourceControlCached::Reset();
	LoreSourceControlUtils::Reset();
}

FText FLoreSourceControlProvider::GetStatusText() const
{
	if (bLoreServerMaintenance)
	{
		return FText(LOCTEXT("LoreServerMaintenance", "The Lore server is undergoing maintenance."));
	}
	if (!bLoreLoggedIn)
	{
		const FString EosAccessToken = FLoreSourceControlModule::Get().GetEosUserAccessToken();
		if ((EosAccessToken == TEXT("INVALID_ACCESS_TOKEN") || EosAccessToken.IsEmpty()))
		{
			return FText(LOCTEXT("LoreEditorLoggedOut", "The Lore environment is not connected.\nPlease log into the editor."));
		}
		else
		{
			if (LoginError.IsEmpty())
			{
				return FText(LOCTEXT("LoreLoggedOut", "The Lore environment is not connected.\nPlease reauthenticate."));
			}
			else
			{
				FFormatNamedArguments Args;
				Args.Add(TEXT("Reason"), FText::FromString(LoginError));

				return FText::Format(LOCTEXT("LoreLoggedOutWithReason", "The Lore environment is not connected.\nReason: {Reason}"), Args);
			}
		}
	}
	if (!bLoreProjectFound)
	{
		return FText(LOCTEXT("LoreProjectMissing", "The Lore project is not initialized."));
	}

	const TArray<FSourceControlProjectInfo>& Projects = LoreSourceControlUtils::GetSourceControlProjects();
	if (Projects.Num() > 0)
	{
		TStringBuilder<256> StringBuilder;

		FText Header = LOCTEXT("LoreStatusTextList", "Projects:\n");
		StringBuilder.Append(Header.ToString());

		for (const FSourceControlProjectInfo& Project : Projects)
		{
			const FString ProjectRoot = Project.ProjectDirectory;
			const FString ProjectName = FPaths::GetCleanFilename(ProjectRoot);
			const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectRoot);
			const FString BranchName = LoreSourceControlCached::GetBranchName(RepositoryRoot);
			const FString BranchCategory = LoreSourceControlCached::GetBranchCategory(RepositoryRoot, BranchName);

			if (RepositoryRoot.IsEmpty())
			{
				StringBuilder.Appendf(TEXT("? %s (NOT LORE)"), *ProjectRoot);
			}
			else if (!LoreSourceControlCached::GetRemoteAvailable(RepositoryRoot))
			{
				StringBuilder.Appendf(TEXT("! %s (NOT AVAILABLE)"), *ProjectRoot);
			}
			else if (!LoreSourceControlCached::GetRemoteAuthorized(RepositoryRoot))
			{
				StringBuilder.Appendf(TEXT("! %s (NOT AUTHORIZED)"), *ProjectRoot);
			}
			else if (BranchCategory == ID_BranchCategory_Personal)
			{
				StringBuilder.Appendf(TEXT("- %s @ '%s'"), *ProjectName, *BranchName);
			}
			else
			{
				const FString Revision = LoreSourceControlCached::GetCurrentRevisionId(RepositoryRoot);
				const uint64  RevisionNumber = LoreSourceControlCached::GetRevisionNumber(Revision);
				StringBuilder.Appendf(TEXT("- %s @ '%s' @ %llu"), *ProjectName, *BranchName, RevisionNumber);
			}

			StringBuilder.Append(TEXT("\n"));
		}

		StringBuilder.RemoveSuffix(1);

		return FText::FromStringView(StringBuilder);
	}
	else
	{
		const FString ProjectRoot = LoreSourceControlUtils::GetSourceControlProjectDir();
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectRoot);
		const FString BranchName = LoreSourceControlCached::GetBranchName(RepositoryRoot);
		if (BranchName != FString())
		{
			FFormatNamedArguments Args;
			Args.Add(TEXT("ProjectRoot"), FText::FromString(ProjectRoot));
			Args.Add(TEXT("Branch"), FText::FromString(BranchName));

			return FText::Format(LOCTEXT("LoreStatusTextWithBranch", "ProjectRoot: {ProjectRoot}\nBranch: {Branch}"), Args);
		}
		else
		{
			FFormatNamedArguments Args;
			Args.Add(TEXT("ProjectRoot"), FText::FromString(ProjectRoot));

			return FText::Format(LOCTEXT("LoreStatusText", "ProjectRoot: {ProjectRoot}"), Args);
		}
	}
}

TMap<ISourceControlProvider::EStatus, FString> FLoreSourceControlProvider::GetStatus() const
{
	return GetStatus(LoreSourceControlUtils::GetSourceControlProjectDir());
}

TMap<ISourceControlProvider::EStatus, FString> FLoreSourceControlProvider::GetStatus(const FString& InPath) const
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(InPath);

	const FString BranchId = LoreSourceControlCached::GetBranchId(RepositoryRoot);
	const FString LocalBranchId = LoreSourceControlCached::GetLocalBranchId(RepositoryRoot);
	const FString RevisionId = LoreSourceControlCached::GetCurrentRevisionId(RepositoryRoot);
	const FString LocalRevisionId = LoreSourceControlCached::GetLocalRevisionId(RepositoryRoot);

	const FString RepositoryRemote = LoreSourceControlHelpers::GetRepositoryRemote(RepositoryRoot);
	const FString RepositoryId = LoreSourceControlCached::GetLocalRepositoryId(RepositoryRoot);

	const FString Branch = 
		(BranchId == LocalBranchId) ? LocalBranchId : FString::Printf(TEXT("%s,%s"), *LocalBranchId, *BranchId);
	const FString Revision = 
		(RevisionId == LocalRevisionId) ? LocalRevisionId : FString::Printf(TEXT("%s,%s"), *LocalRevisionId, *RevisionId);

	const bool bRemoteAvailable = LoreSourceControlCached::GetRemoteAvailable(RepositoryRoot);
	const bool bRemoteAuthorized = LoreSourceControlCached::GetRemoteAuthorized(RepositoryRoot);
	const bool bAvailable = (bRemoteAvailable && bRemoteAuthorized) && !bLoreServerMaintenance && bLoreProjectFound;

	TMap<EStatus, FString> Result;
	Result.Add(EStatus::Enabled, IsEnabled() ? TEXT("Yes") : TEXT("No"));
	Result.Add(EStatus::Connected, (IsEnabled() && bAvailable) ? TEXT("Yes") : TEXT("No"));
	Result.Add(EStatus::WorkspacePath, IsEnabled() ? RepositoryRoot : FString());
	Result.Add(EStatus::Branch, IsEnabled() ? Branch : FString());
	Result.Add(EStatus::Changeset, IsEnabled() ? Revision : FString());
	Result.Add(EStatus::Remote, IsEnabled() ? RepositoryRemote : FString());
	Result.Add(EStatus::Repository, IsEnabled() ? RepositoryId : FString());
	Result.Add(EStatus::User, IsEnabled() ? LoreSourceControlCached::GetUserId() : FString());
	return Result;
}

bool FLoreSourceControlProvider::IsAvailable() const
{
	return bLoreProjectFound && !bLoreServerMaintenance && bLoreLoggedIn;
}

bool FLoreSourceControlProvider::IsEnabled() const
{
	return true;
}

const FName& FLoreSourceControlProvider::GetName(void) const
{
	static FName ProviderName("Lore");
	return ProviderName;
}

ECommandResult::Type FLoreSourceControlProvider::GetState(const TArray<FString>& InFiles, TArray<TSharedRef<ISourceControlState, ESPMode::ThreadSafe>>& OutState, EStateCacheUsage::Type InStateCacheUsage)
{
	check(IsInGameThread());

	if (!IsEnabled())
	{
		return ECommandResult::Failed;
	}

	TArray<FString> AbsoluteFiles = SourceControlHelpers::AbsoluteFilenames(InFiles);

	if (InStateCacheUsage == EStateCacheUsage::ForceUpdate)
	{
		Execute(ISourceControlOperation::Create<FUpdateStatus>(), AbsoluteFiles);
	}

	OutState.Reserve(AbsoluteFiles.Num());
	for (TArray<FString>::TConstIterator It(AbsoluteFiles); It; It++)
	{
		OutState.Add(GetStateInternal(*It));
	}

	return ECommandResult::Succeeded;
}

ECommandResult::Type FLoreSourceControlProvider::GetState(const TArray<FSourceControlChangelistRef>& InChangelists, TArray<FSourceControlChangelistStateRef>& OutState, EStateCacheUsage::Type InStateCacheUsage)
{
	return ECommandResult::Failed;
}

TArray<FSourceControlStateRef> FLoreSourceControlProvider::GetCachedStateByPredicate(TFunctionRef<bool(const FSourceControlStateRef&)> Predicate) const
{
	check(IsInGameThread());

	TArray<FSourceControlStateRef> Result;
	for (const auto& CacheItem : StateCache)
	{
		FSourceControlStateRef State = CacheItem.Value;
		if (Predicate(State))
		{
			Result.Add(State);
		}
	}
	return Result;
}

TArray<FString> FLoreSourceControlProvider::GetCachedConflictsRemaining() const
{
	check(IsInGameThread());

	return ConflictsRemaining.Array();
}

TArray<FString> FLoreSourceControlProvider::GetCachedConflictsUpcoming() const
{
	check(IsInGameThread());

	return ConflictsUpcoming.Array();
}

TArray<FString> FLoreSourceControlProvider::GetCachedSavesUpcoming() const
{
	check(IsInGameThread());

	return SavesUpcoming.Array();
}

bool FLoreSourceControlProvider::RemoveFileFromCache(const FString& Filename)
{
	check(IsInGameThread());

	ConflictsRemaining.Remove(Filename);
	ConflictsUpcoming.Remove(Filename);
	SavesUpcoming.Remove(Filename);

	return StateCache.Remove(Filename) > 0;
}

FDelegateHandle FLoreSourceControlProvider::RegisterSourceControlStateChanged_Handle(const FSourceControlStateChanged::FDelegate& SourceControlStateChanged)
{
	return OnSourceControlStateChanged.Add(SourceControlStateChanged);
}

void FLoreSourceControlProvider::UnregisterSourceControlStateChanged_Handle(FDelegateHandle Handle)
{
	OnSourceControlStateChanged.Remove(Handle);
}

ECommandResult::Type FLoreSourceControlProvider::Execute(const FSourceControlOperationRef& InOperation, FSourceControlChangelistPtr InChangelist, const TArray<FString>& InFiles, EConcurrency::Type InConcurrency, const FSourceControlOperationComplete& InOperationCompleteDelegate)
{
	check(IsInGameThread());

	TArray<FString> AbsoluteFiles = SourceControlHelpers::AbsoluteFilenames(InFiles);

	// Query to get all files that are in the 'Unknown' state.
	auto FilterUnknownFiles =
		[this](const TArray<FString>& InFiles) -> TArray<FString>
		{
			TArray<FString> UnknownFiles;
			for (const FString& Filename : InFiles)
			{
				FSourceControlStateRef State = GetStateInternal(Filename);
				if (State->IsUnknown())
				{
					UnknownFiles.Emplace(Filename);
				}
			}
			return UnknownFiles;
		};


	// Query to see if we need to perform this operation and on which files
	if (InOperation->GetName() == FName("UpdateStatus") && CVarLoreRevisionControlOptimizeUpdateStatus.GetValueOnGameThread())
	{
		TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FUpdateStatus>(InOperation);
		if (!Operation->ShouldUpdateHistory() && !Operation->ShouldForceUpdate() && !Operation->ShouldUpdateModifiedState()) // If set, always perform operation.
		{
			TArray<FString> FilteredFiles = FilterUnknownFiles(AbsoluteFiles);
			if (AbsoluteFiles.Num() != FilteredFiles.Num())
			{
				if (FilteredFiles.Num() == 0)
				{
					UE_LOGF(LogSourceControl, Verbose, "FUpdateStatus operation on %d file(s) dropped.", AbsoluteFiles.Num());

					// Status is already known for all of the files.
					// However, there could be source control operations in flight, so wait until those are completed,
					// as they could update the file state. This being a 'synchronous' query indicates an accurate
					// file state is important to the caller.
					if (InConcurrency == EConcurrency::Synchronous)
					{
						WaitUntilAsynchronousUpdatesCompleted();
					}

					// Call the completion delegate.
					InOperationCompleteDelegate.ExecuteIfBound(Operation, ECommandResult::Succeeded);

					// Early out.
					return ECommandResult::Succeeded;
				}
				else
				{
					UE_LOGF(LogSourceControl, Verbose, "FUpdateStatus operation reduced from %d to %d file(s).", AbsoluteFiles.Num(), FilteredFiles.Num());

					// Status is not known for a subset of the files.
					AbsoluteFiles = MoveTemp(FilteredFiles);
				}
			}
		}
	}

	if (InConcurrency == EConcurrency::Synchronous)
	{
		// Enforce completion of asynchronous saves if performing a synchronous operation.
		// These are generally the operations that trigger I/O that could cause conflicts.
		WaitUntilAsynchronousSaveCompleted();
	}

	// Query to see if we allow this operation
	TSharedPtr<ILoreSourceControlWorker, ESPMode::ThreadSafe> Worker = CreateWorker(InOperation, AbsoluteFiles);
	if (!Worker.IsValid())
	{
		// This operation is unsupported by this source control provider
		FFormatNamedArguments Arguments;
		Arguments.Add(TEXT("OperationName"), FText::FromName(InOperation->GetName()));
		Arguments.Add(TEXT("ProviderName"), FText::FromName(GetName()));
		FText Message = FText::Format(LOCTEXT("UnsupportedOperation", "Operation '{OperationName}' not supported by revision control provider '{ProviderName}'"), Arguments);

		FMessageLog("SourceControl").Error(Message);
		InOperation->AddErrorMessge(Message);

		InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Failed);
		return ECommandResult::Failed;
	}

	// Fire off operation
	if (InConcurrency == EConcurrency::Synchronous)
	{
		FLoreSourceControlCommand* Command = new FLoreSourceControlCommand(InOperation, Worker.ToSharedRef(), AbsoluteFiles);
		Command->bAutoDelete = false;
		Command->bAutoReturnResults = false;
		Command->OperationCompleteDelegate = InOperationCompleteDelegate;
		return ExecuteSynchronousCommand(*Command);
	}
	else
	{
		FLoreSourceControlCommand* Command = new FLoreSourceControlCommand(InOperation, Worker.ToSharedRef(), AbsoluteFiles);
		Command->bAutoDelete = true;
		Command->bAutoReturnResults = true;
		Command->OperationCompleteDelegate = InOperationCompleteDelegate;
		return IssueCommand(*Command);
	}
}

bool FLoreSourceControlProvider::CanExecuteOperation(const FSourceControlOperationRef& InOperation) const
{
	return (WorkersMap.Find(InOperation->GetName()) != nullptr);
}

bool FLoreSourceControlProvider::CanCancelOperation(const FSourceControlOperationRef& InOperation) const
{
	return false;
}

void FLoreSourceControlProvider::CancelOperation(const FSourceControlOperationRef& InOperation)
{
}

bool FLoreSourceControlProvider::UsesLocalReadOnlyState() const
{
	return false;
}

bool FLoreSourceControlProvider::UsesChangelists() const
{
	return false;
}

bool FLoreSourceControlProvider::UsesUncontrolledChangelists() const
{
	return false;
}

bool FLoreSourceControlProvider::UsesCheckout() const
{
	// When project state is rewound, we do not allow any checkouts or auto-checkouts.
	const bool bIsRewound = FLoreSourceControlModule::Get().GetClientInfo().IsLocalRewound();
	return bIsRewound ? false : true;
}

bool FLoreSourceControlProvider::UsesFileRevisions() const
{
	return false;
}

bool FLoreSourceControlProvider::UsesSnapshots() const
{
	return true;
}

bool FLoreSourceControlProvider::UsesSoftRevertOnDelete() const
{
	return CVarLoreRevisionControlOptimizeSoftRevertOnDelete.GetValueOnAnyThread();
}

bool FLoreSourceControlProvider::AllowsDiffAgainstDepot() const
{
	return true;
}

TOptional<bool> FLoreSourceControlProvider::HasChangesToSync() const
{
	const TArray<FSourceControlProjectInfo>& Projects = LoreSourceControlUtils::GetSourceControlProjects();
	if (Projects.Num() > 0)
	{
		int32 NumRepositories = 0;
		for (const FSourceControlProjectInfo& Project : Projects)
		{
			const FString& ProjectRoot = Project.ProjectDirectory;
			const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectRoot);
			if (RepositoryRoot.IsEmpty())
			{
				continue;
			}

			++NumRepositories;

			const FString LatestSnapshotId = FLoreSourceControlModule::Get().GetClientInfo().GetLatestSnapshotId(RepositoryRoot);
			const FString LocalSnapshotId = FLoreSourceControlModule::Get().GetClientInfo().GetLocalSnapshotId(RepositoryRoot);
			if (LatestSnapshotId != LocalSnapshotId && LatestSnapshotId != FString())
			{
				return TOptional<bool>(true);
			}
		}

		if (NumRepositories == 0)
		{
			return TOptional<bool>();
		}
	}
	else
	{
		const FString ProjectRoot = LoreSourceControlUtils::GetSourceControlProjectDir();
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectRoot);
		if (RepositoryRoot.IsEmpty())
		{
			return TOptional<bool>();
		}

		// Is the latest snapshot id different from the local snapshot id?
		const FString LatestSnapshotId = FLoreSourceControlModule::Get().GetClientInfo().GetLatestSnapshotId(RepositoryRoot);
		const FString LocalSnapshotId = FLoreSourceControlModule::Get().GetClientInfo().GetLocalSnapshotId(RepositoryRoot);
		if (LatestSnapshotId != LocalSnapshotId && LatestSnapshotId != FString())
		{
			// If so, client is not on the latest revision.
			return TOptional<bool>(true);
		}
	}

	return TOptional<bool>(false);
}

TOptional<bool> FLoreSourceControlProvider::HasChangesToCheckIn() const
{
	const TArray<FSourceControlProjectInfo>& Projects = LoreSourceControlUtils::GetSourceControlProjects();
	if (Projects.Num() > 0)
	{
		int32 NumRepositories = 0;
		for (const FSourceControlProjectInfo& Project : Projects)
		{
			const FString& ProjectRoot = Project.ProjectDirectory;
			const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectRoot);
			if (RepositoryRoot.IsEmpty())
			{
				continue;
			}

			++NumRepositories;
			
			const uint32 NumLocalFileChanges = LoreSourceControlCached::GetLocalFileChanges(RepositoryRoot);
			if (NumLocalFileChanges > 0)
			{
				return TOptional<bool>(true);
			}
		}

		if (NumRepositories == 0)
		{
			return TOptional<bool>();
		}
	}
	else
	{
		const FString ProjectRoot = LoreSourceControlUtils::GetSourceControlProjectDir();
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(ProjectRoot);
		if (RepositoryRoot.IsEmpty())
		{
			return TOptional<bool>();
		}

		const uint32 NumLocalFileChanges = LoreSourceControlCached::GetLocalFileChanges(RepositoryRoot);
		if (NumLocalFileChanges > 0)
		{
			return TOptional<bool>(true);
		}
	}

	return TOptional<bool>(false);
}

void FLoreSourceControlProvider::Tick()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FLoreSourceControlProvider::Tick);

	check(IsInGameThread());

	TickTasks();
	TickInternal();
	TickPrefetch();

	if (!bLoreProjectFound)
	{
		bLoreProjectFound = CheckLoreProject();
	}

	FLoreSourceControlModule& LoreSourceControlModule = FLoreSourceControlModule::Get();

	if (CommandQueue.Num() == 0 && IsAvailable())
	{
		// Queue asynchronous update statuses.
		const bool bInitialStatusScheduled = (InitialStatusScheduled.Num() > 0);
		if (bInitialStatusScheduled)
		{
			// Group all paths inside the same repository together.
			TMap<FString, TArray<FString>> Scheduled;
			for (const FString& Location : LoreSourceControlUtils::GetSourceControlLocations())
			{
				if (const FString* RepositoryRoot = Algo::FindByPredicate(InitialStatusScheduled, [&Location](const FString& Root) { return FPathViews::IsParentPathOf(Root, Location); }))
				{
					const bool bPerformed = InitialStatusPerformed.Contains(Location);
					if (!bPerformed)
					{
						Scheduled.FindOrAdd(*RepositoryRoot).Add(Location);
					}
					else
					{
						// Track to update InitialStatusScheduled below.
						Scheduled.FindOrAdd(*RepositoryRoot);
					}
				}
			}

			// Schedule a single FUpdateStatus per repository.
			for (const TPair<FString, TArray<FString>>& Entry : Scheduled)
			{
				const TArray<FString>& Locations = Entry.Value;
				if (Locations.Num() > 0)
				{
					TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> Operation = ISourceControlOperation::Create<FUpdateStatus>();
					Operation->SetForceUpdate(true);

					if (Execute(Operation, Entry.Value, EConcurrency::Asynchronous) == ECommandResult::Succeeded)
					{
						InitialStatusPerformed.Append(Locations);
						InitialStatusScheduled.Remove(Entry.Key);
					}
				}
				else
				{
					InitialStatusScheduled.Remove(Entry.Key);
				}
			}
		}

		// Queue asynchronous save.
		const bool bSaveEnabled = LoreSourceControlModule.GetAutoBackupOnSave();
		const bool bSaveScheduled = (SaveScheduled.Num() > 0);
		const bool bSavePending = (NumOngoingSaves > 0);
		const bool bSaveUpcoming = (SavesUpcoming.Num() > 0);
		if (bSaveEnabled && bSaveScheduled && !bSavePending && bSaveUpcoming)
		{
			const int32 TimeSaveInterval = LoreSourceControlCVars::CVarLoreRevisionControlAsyncSaveIntervalV2.GetValueOnGameThread();
			const FDateTime TimeSaveScheduled = TimeLastCommandProcessed + FTimespan::FromSeconds(TimeSaveInterval);
			const FDateTime Now = FDateTime::UtcNow();
			if (Now > TimeSaveScheduled)
			{
				if (const FString* RepositoryRoot = SaveScheduled.FindArbitraryElement())
				{
					EConcurrency::Type Concurrency = CVarLoreRevisionControlOptimizeAsynchronousSave.GetValueOnGameThread()
						? EConcurrency::Asynchronous
						: EConcurrency::Synchronous;

					if (Execute(ISourceControlOperation::Create<FSave>(), SavesUpcoming.Array(), Concurrency) == ECommandResult::Succeeded)
					{
						SavesUpcoming.Empty();
						SaveScheduled.Remove(*RepositoryRoot);
					}
				}
			}
		}
		// Queue asynchronous push.
		const bool bPushScheduled = (PushScheduled.Num() > 0);
		const bool bPushPending = (NumOngoingPushes > 0);
		if (bPushScheduled && !bSaveScheduled && !bSavePending && !bPushPending)
		{
			const int32 TimePushInterval = LoreSourceControlCVars::CVarLoreRevisionControlAsyncPushIntervalV2.GetValueOnGameThread();
			const FDateTime TimePushScheduled = TimeLastCommandProcessed + FTimespan::FromSeconds(TimePushInterval);
			const FDateTime Now = FDateTime::UtcNow();
			if (Now > TimePushScheduled)
			{
				if (const TPair<FString, FString>* Entry = PushScheduled.FindArbitraryElement())
				{
					const FString& RepositoryRoot = Entry->Key;
					const FString& BranchName = Entry->Value;

					auto Operation = ISourceControlOperation::Create<FBranchPush>();
					Operation->SetBranch(BranchName);

					if (Execute(Operation, TArray<FString>{ RepositoryRoot }, EConcurrency::Asynchronous) == ECommandResult::Succeeded)
					{
						PushScheduled.Remove(*Entry);
					}
				}
			}
		}
	}

	if (bContentChanged.load())
	{
		bContentChanged = false;
		UpdateSourceControlProjects();
	}

	LoreSourceControlModule.GetClientInfo().Tick();
	LoreSourceControlModule.GetAssetsTracker().Tick();
}

void FLoreSourceControlProvider::TickTasks()
{
	check(IsInGameThread());

	LoreSourceControlTasks::ProcessGameThreadUntilIdle();
}

void FLoreSourceControlProvider::TickInternal()
{
	check(IsInGameThread());

	bool bStatesUpdated = false;

	for (int32 CommandIndex = 0; CommandIndex < CommandQueue.Num(); ++CommandIndex)
	{
		FLoreSourceControlCommand& Command = *CommandQueue[CommandIndex];

		if (Command.bExecuteProcessed)
		{
			TimeLastCommandProcessed = FDateTime::UtcNow();

			// Remove command from the queue
			CommandQueue.RemoveAt(CommandIndex);

			// Update operation counts.
			if (Command.Operation->GetName() == TEXT("Save"))
			{
				check(NumOngoingSaves > 0);
				NumOngoingSaves--;
			}
			if (Command.Operation->GetName() == TEXT("BranchPush"))
			{
				check(NumOngoingPushes > 0);
				NumOngoingPushes--;
			}
			if (Command.Operation->GetName() == TEXT("UpdateStatus"))
			{
				check(NumOngoingUpdates > 0);
				NumOngoingUpdates--;
			}

			// Let command update the states of any files
			bStatesUpdated |= Command.Worker->PostExecute(Command);

			// Schedule push for branch merges
			if (Command.Operation->GetName() == TEXT("BranchMerge"))
			{
				const FString RepositoryRoot = Command.Files.Num() > 0
					? LoreSourceControlUtils::FindRepositoryRoot(Command.Files[0])
					: LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
				const FString BranchName = LoreSourceControlCached::GetBranchName(RepositoryRoot);
				SchedulePush(RepositoryRoot, BranchName);
			}

			// Update scheduled saves that have become unnecessary.
			if (Command.Operation->GetName() == TEXT("BranchCreate") ||
				Command.Operation->GetName() == TEXT("BranchSwitch") ||
				Command.Operation->GetName() == TEXT("BranchMerge"))
			{
				const FString RepositoryRoot = Command.Files.Num() > 0
					? LoreSourceControlUtils::FindRepositoryRoot(Command.Files[0])
					: LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
				SaveScheduled.Remove(RepositoryRoot);
			}

			// Update on connect attempt.
			if (Command.Operation->GetName() == TEXT("Connect"))
			{
				// Update source control projects as a repository might have been created.
				UpdateSourceControlProjects();

				const bool bWasConnected = IsAvailable();
				bLoreProjectFound = CheckLoreProject();
				bLoreLoggedIn = Command.bCommandSuccessful;
				const bool bNowConnected = IsAvailable();

				// Update error message that gets displayed in the status text.
				LoginError = Command.bCommandSuccessful ? FString() : GetCommandError(Command);

				// Update dialogs on connect. While disconnected, Nexus events might have been missed.
				if (!bWasConnected && bNowConnected)
				{
					LoreSourceControlConflictResolution::Get()->Refresh();
					LoreSourceControlBranchExplorerController::Get()->Refresh();
					LoreSourceControlBranchHistoryController::Get()->Refresh();
				}

				// Update modified states from scratch on connect after disconnecting.
				if (!bWasConnected && bNowConnected)
				{
					InitialStatusPerformed.Empty();
				}

				// Update modified states on connect by doing an asynchronous UpdateStatus.
				if (bNowConnected)
				{
					if (Command.Files.Num() > 0)
					{
						TArray<FString> RepositoryRoots = LoreSourceControlUtils::FindRepositoryRoots(Command.Files);
						InitialStatusScheduled.Append(MoveTemp(RepositoryRoots));
					}
					else
					{
						FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
						if (RepositoryRoot.Len() > 0)
						{
							InitialStatusScheduled.Emplace(MoveTemp(RepositoryRoot));
						}
					}
				}

				// Update unmodified states on connect by doing a prefetch of default states.
				const bool bPrefetchUnchangedEnabled = CVarLoreRevisionControlOptimizePrefetchUnchanged.GetValueOnGameThread();
				if (!bWasConnected && bNowConnected && bPrefetchUnchangedEnabled && !bLorePrefetched)
				{
					SchedulePrefetch();
				}
			}
			// Update operation statuses.
			if (Command.Operation->GetName() == TEXT("Save"))
			{
				FTimespan Duration = FDateTime::UtcNow() - Command.UtcTimeCreated;
				UE_LOGF(LogSourceControl, Verbose, "Async save completed - took %ls.", *Duration.ToString(TEXT("%m.%s:%f")));

				const TArray<FString> RepositoryRoots = LoreSourceControlUtils::FindRepositoryRoots(Command.Files);
				for (const FString& RepositoryRoot : RepositoryRoots)
				{
					const FString BranchName = LoreSourceControlCached::GetBranchName(RepositoryRoot);
					SchedulePush(RepositoryRoot, BranchName);
				}
			}
			if (Command.Operation->GetName() == TEXT("BranchPush"))
			{
				FTimespan Duration = FDateTime::UtcNow() - Command.UtcTimeCreated;
				UE_LOGF(LogSourceControl, Verbose, "Async push completed - took %ls.", *Duration.ToString(TEXT("%m.%s:%f")));
			}

			// Update login state on network / service error - by main project connection status.
			if (bLoreLoggedIn)
			{
				const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
				if (RepositoryRoot.Len() > 0)
				{
					const bool bRemoteAvailable = LoreSourceControlCached::GetRemoteAvailable(RepositoryRoot);
					const bool bRemoteAuthorized = LoreSourceControlCached::GetRemoteAuthorized(RepositoryRoot);
					if (!bRemoteAvailable)
					{
						bLoreLoggedIn = false;
						LoginError = NSLOCTEXT("LoreSourceControl", "LoreProjectNotAvailable", "The Lore repository could not be accessed because the remote server is not available. Check your network connectivity.").ToString();
					}
					else if (!bRemoteAuthorized)
					{
						bLoreLoggedIn = false;
						LoginError = NSLOCTEXT("LoreSourceControl", "LoreProjectNotAuthorized", "The Lore repository could not be accessed due to lack of permissions. Check with your administrator.").ToString();
					}
				}
			}

			// Update login state on network / service error - by error message.
			if (bLoreLoggedIn)
			{
				const FString ConnectFailedText(TEXT("Failed to connect to"));
				const FString DnsFailedText(TEXT("No such host is known"));

				for (const FString& ErrorMessage : Command.ErrorMessages)
				{
					if (ErrorMessage.Contains(ConnectFailedText) ||
						ErrorMessage.Contains(DnsFailedText))
					{
						bLoreLoggedIn = false;
						LoginError = GetCommandError(Command);
					}
				}
			}

			// Update login state on usable error.
			if (bLoreLoggedIn)
			{
				const FString RepositoryUnusableText(TEXT("The Lore project is not usable right now."));

				for (const FString& ErrorMessage : Command.ErrorMessages)
				{
					if (ErrorMessage.StartsWith(RepositoryUnusableText))
					{
						bLoreLoggedIn = false;
						LoginError = GetCommandError(Command);
					}
				}
			}

			// Update server state.
			const FString ServerMaintenanceText(TEXT("Lore is undergoing maintenance."));
			bLoreServerMaintenance = Command.ErrorMessages.Contains(ServerMaintenanceText);

			// Dump any messages to output log
			FMessageLog SourceControlLog("SourceControl");
			if (Command.Operation->ShouldLogErrors())
			{
				for (int32 ErrorIndex = 0; ErrorIndex < Command.ErrorMessages.Num(); ++ErrorIndex)
				{
					SourceControlLog.Error(FText::FromString(Command.ErrorMessages[ErrorIndex]));
				}
				for (int32 WarningIndex = 0; WarningIndex < Command.WarningMessages.Num(); ++WarningIndex)
				{
					SourceControlLog.Warning(FText::FromString(Command.WarningMessages[WarningIndex]));
				}
			}
			if (Command.Operation->ShouldLogInfos())
			{
				for (int32 InfoIndex = 0; InfoIndex < Command.InfoMessages.Num(); ++InfoIndex)
				{
					SourceControlLog.Info(FText::FromString(Command.InfoMessages[InfoIndex]));
				}
			}

			// Command might want to automatically return their results
			if (Command.bAutoReturnResults)
			{
				Command.ReturnResults();
			}

			// Commands that are left in the array during a tick need to be deleted
			if (Command.bAutoDelete)
			{
				// Only delete commands that are not running 'synchronously'
				delete &Command;
			}

			// Only do one command per tick loop, as we dont want concurrent modification
			// of the command queue (which can happen in the completion delegate)
			break;
		}
	}

	if (bStatesUpdated)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FLoreSourceControlProvider::Tick::BroadcastStateUpdate);
		OnSourceControlStateChanged.Broadcast();
	}
}

void FLoreSourceControlProvider::TickPrefetch()
{
	if (PrefetchFuture.IsValid() && PrefetchFuture.IsReady())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FLoreSourceControlProvider::FinishPrefetch);

		TArray<FString> Files = PrefetchFuture.Get();
		for (const FString& FileName : Files)
		{
			if (!StateCache.Contains(FileName))
			{
				FLoreSourceControlStateRef State = MakeShared<FLoreSourceControlState>(FileName);
				State->TimeStamp = 0;
				State->State = ELoreState::Unchanged;
				State->bMergeable = LoreSourceControlHelpers::IsFileMergeable(FileName);
				State->bExclusive = !State->bMergeable;

				StateCache.Emplace(FileName, State);
			}
		}

		PrefetchFuture.Reset();
	}
}

void FLoreSourceControlProvider::UpdateCVars(const bool bInIsLore)
{
	auto UpdateCVar = [bInIsLore](IConsoleVariable* CVar, TOptional<bool>& PreviousValue)
	{
		if (bInIsLore)
		{
			if (!PreviousValue.IsSet())
			{
				PreviousValue = CVar->GetBool();
			}
			CVar->Set(true);
		}
		else if (PreviousValue.IsSet())
		{
			CVar->Set(PreviousValue.GetValue());
			PreviousValue.Reset();
		}
	};

	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("SourceControl.DisplaySyncStatus")); ensure(CVar))
	{
		UpdateCVar(CVar, PreviousDisplaySyncStatus);
	}
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("SourceControl.DisplayCheckInStatus")); ensure(CVar))
	{
		UpdateCVar(CVar, PreviousDisplayCheckInStatus);
	}
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("SourceControl.EnableWorldReload")); ensure(CVar))
	{
		UpdateCVar(CVar, PreviousEnableWorldReload);
	}
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("SourceControl.Revert.EnableFromSceneOutliner")); ensure(CVar))
	{
		UpdateCVar(CVar, PreviousRevertEnableFromSceneOutliner);
	}
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("SourceControl.Revert.EnableFromSubmitWidget")); ensure(CVar))
	{
		UpdateCVar(CVar, PreviousRevertEnableFromSubmitWidget);
	}
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("SourceControl.RevertUnsaved.Enable")); ensure(CVar))
	{
		UpdateCVar(CVar, PreviousRevertUnsavedEnable);
	}
}

void FLoreSourceControlProvider::UpdateSourceControlProjects()
{
	LoreSourceControlUtils::UpdateSourceControlProjectDir(GetSourceControlProjectDir());
	LoreSourceControlUtils::UpdateSourceControlProjects(GetSourceControlProjects());
}

void FLoreSourceControlProvider::RegisterHandlers()
{
	if (!bHandlersRegistered)
	{
		UPackage::PreSavePackageWithContextEvent.AddRaw(this, &FLoreSourceControlProvider::OnPreSavePackageWithContextEvent);
		UPackage::PackageSavedWithContextEvent.AddRaw(this, &FLoreSourceControlProvider::OnPackageSavedWithContextEvent);
		FEditorDelegates::PreSaveWorldWithContext.AddRaw(this, &FLoreSourceControlProvider::OnPreSaveWorldWithContext);
		FEditorDelegates::PostSaveWorldWithContext.AddRaw(this, &FLoreSourceControlProvider::OnPostSaveWorldWithContext);
		FEditorDelegates::PreSaveExternalActors.AddRaw(this, &FLoreSourceControlProvider::OnPreSaveExternalActors);
		FEditorDelegates::PostSaveExternalActors.AddRaw(this, &FLoreSourceControlProvider::OnPostSaveExternalActors);
		FEditorDelegates::OnAssetsPreDelete.AddRaw(this, &FLoreSourceControlProvider::OnAssetsPreDelete);
		FEditorDelegates::OnPreDestructiveAssetActionWithArgs.AddRaw(this, &FLoreSourceControlProvider::OnPreDestructiveAssetAction);
		ISourceControlModule::Get().OnCustomProjectsChanged().AddRaw(this, &FLoreSourceControlProvider::OnCustomProjectsChanged);
		FPackageName::OnContentPathMounted().AddRaw(this, &FLoreSourceControlProvider::OnMountedContentChanged);
		FPackageName::OnContentPathDismounted().AddRaw(this, &FLoreSourceControlProvider::OnMountedContentChanged);

		bHandlersRegistered = true;
	}
}

void FLoreSourceControlProvider::UnregisterHandlers()
{
	if (bHandlersRegistered)
	{
		FPackageName::OnContentPathDismounted().RemoveAll(this);
		FPackageName::OnContentPathMounted().RemoveAll(this);
		ISourceControlModule::Get().OnCustomProjectsChanged().RemoveAll(this);
		FEditorDelegates::OnPreDestructiveAssetActionWithArgs.RemoveAll(this);
		FEditorDelegates::OnAssetsPreDelete.RemoveAll(this);
		FEditorDelegates::PostSaveExternalActors.RemoveAll(this);
		FEditorDelegates::PreSaveExternalActors.RemoveAll(this);
		FEditorDelegates::PostSaveWorldWithContext.RemoveAll(this);
		FEditorDelegates::PreSaveWorldWithContext.RemoveAll(this);
		UPackage::PackageSavedWithContextEvent.RemoveAll(this);
		UPackage::PreSavePackageWithContextEvent.RemoveAll(this);

		bHandlersRegistered = false;
	}
}

void FLoreSourceControlProvider::OnCustomProjectsChanged()
{
	bContentChanged = true;
}

void FLoreSourceControlProvider::OnMountedContentChanged(const FString& InAssetPath, const FString& InContentPath)
{
	bContentChanged = true;
}

TArray<TSharedRef<ISourceControlLabel>> FLoreSourceControlProvider::GetLabels(const FString& InMatchingSpec) const
{
	return TArray<TSharedRef<ISourceControlLabel>>();
}

TArray<FSourceControlChangelistRef> FLoreSourceControlProvider::GetChangelists(EStateCacheUsage::Type InStateCacheUsage)
{
	return TArray<FSourceControlChangelistRef>();
}

#if SOURCE_CONTROL_WITH_SLATE
TSharedRef<class SWidget> FLoreSourceControlProvider::MakeSettingsWidget() const
{
	return SNew(SLoreSourceControlSettings);
}
#endif // SOURCE_CONTROL_WITH_SLATE

void FLoreSourceControlProvider::RegisterWorker(const FName& InName, const FGetLoreSourceControlWorker& InDelegate)
{
	WorkersMap.Add(InName, InDelegate);
}

TSharedPtr<ILoreSourceControlWorker, ESPMode::ThreadSafe> FLoreSourceControlProvider::CreateWorker(const FSourceControlOperationRef& InOperation, const TArray<FString>& InFiles) const
{
	const FGetLoreSourceControlWorker* Operation = WorkersMap.Find(InOperation->GetName());
	if (Operation != nullptr)
	{
		return Operation->Execute(); // Creates the ILoreSourceControlWorker.
	}

	return nullptr;
}

ECommandResult::Type FLoreSourceControlProvider::ExecuteSynchronousCommand(FLoreSourceControlCommand& InCommand)
{
	using namespace LoreSourceControlProgress;

	TRACE_CPUPROFILER_EVENT_SCOPE(FLoreSourceControlProvider::ExecuteSynchronousCommand);

	ECommandResult::Type Result = ECommandResult::Failed;

	// Display the progress dialog.
	{
		TSharedPtr<FLoreScopedSourceControlProgress> ProgressDialog = MakeShared<FLoreScopedSourceControlProgress>(InCommand);

		// Make sure the current progress receiver is set.
		InCommand.ProgressReceiver = ProgressDialog;

		// Issue the command asynchronously...
		IssueCommand(InCommand);

		// ... then wait for its completion (thus making it synchronous)
		while (!InCommand.bExecuteProcessed)
		{
			// Tick the progress dialog.
			ProgressDialog->Tick();

			// Tick the Lore tasks to ensure progress on other work that needs to happen on the main thread.
			// For example: extracting metadata or unlinking packages.
			TickTasks();

			// Sleep for a bit so we don't busy-wait so much.
			FPlatformProcess::Sleep(0.01f);
		}

		// Make sure the current progress received is unset.
		InCommand.ProgressReceiver = nullptr;
	}

	// Tick the command queue now that the progress dialog is cleaned up.
	// This will also return results for any asynchronous operations that happened to be in the queue and have completed.
	// Only wait until the synchronous operation is no longer in the queue - don't wait on long running asynchronous operations.
	while (CommandQueue.Contains(&InCommand))
	{
		TickTasks();
		TickInternal();

		FPlatformProcess::Sleep(0.001f);
	}
	
	// Check if we need to do conflict resolution.
	if (InCommand.bConflictResolution)
	{
		// What action does the user wish to take?
		EConflictResults::Type DialogResult = ShowConflictDialog(this, InCommand);
		if (DialogResult == EConflictResults::CONFLICT_FOCUS)
		{
			FLoreSourceControlModule::Get().RequestConflictResolutionPanelFocus();
		}
	}

	// Return results for the synchronous operation being executed.
	InCommand.ReturnResults();

	if (InCommand.bCommandSuccessful)
	{
		Result = ECommandResult::Succeeded;
	}
	if (InCommand.bCommandCancelled)
	{
		Result = ECommandResult::Cancelled;
	}

	// Delete the command now (asynchronous commands are deleted in the Tick() method)
	check(!InCommand.bAutoDelete);

	// Ensure commands that are not auto deleted do not end up in the command queue
	if (CommandQueue.Contains(&InCommand))
	{
		CommandQueue.Remove(&InCommand);
	}
	delete &InCommand;

	return Result;
}

ECommandResult::Type FLoreSourceControlProvider::IssueCommand(FLoreSourceControlCommand& InCommand)
{
	InCommand.Worker->PreExecute(InCommand);

	if (GThreadPool != nullptr)
	{
		// Keep track of asynchronous saves starting so we can later wait on them if needed.
		if (InCommand.Operation->GetName() == TEXT("Save"))
		{
			NumOngoingSaves++;
		}
		// Keep track of asynchronous pushes starting so we can later wait on them if needed.
		if (InCommand.Operation->GetName() == TEXT("BranchPush"))
		{
			NumOngoingPushes++;
		}
		// Keep track of asynchronous updates starting so we can later wait on them if needed.
		if (InCommand.Operation->GetName() == TEXT("UpdateStatus"))
		{
			NumOngoingUpdates++;
		}

		// Queue this to our worker thread(s) for resolving
		GThreadPool->AddQueuedWork(&InCommand);
		CommandQueue.Add(&InCommand);
		return ECommandResult::Succeeded;
	}
	else
	{
		FText Message(LOCTEXT("NoSCCThreads", "There are no threads available to process the revision control command."));

		FMessageLog("SourceControl").Error(Message);
		InCommand.bCommandSuccessful = false;
		InCommand.Operation->AddErrorMessge(Message);

		return InCommand.ReturnResults();
	}
}

void FLoreSourceControlProvider::WaitUntilAsynchronousPrefetchCompleted()
{
	check(IsInGameThread());

	if (PrefetchFuture.IsValid())
	{
		FScopedSlowTask WaitTask(1.f, LOCTEXT("WaitingPrefetch", "Finishing Revision Control prefetch..."));
		WaitTask.MakeDialogDelayed(2.f);
		WaitTask.EnterProgressFrame(1.f);

		PrefetchFuture.Wait();
		PrefetchFuture.Reset();
	}
}

void FLoreSourceControlProvider::WaitUntilAsynchronousSaveCompleted()
{
	check(IsInGameThread());

	if (NumOngoingSaves > 0)
	{
		WaitUntilIdle();
	}
}

void FLoreSourceControlProvider::WaitUntilAsynchronousUpdatesCompleted()
{
	check(IsInGameThread());

	if (NumOngoingUpdates > 0)
	{
		WaitUntilIdle();
	}
}

void FLoreSourceControlProvider::WaitUntilUnchangedLocksReleased()
{
	if (!IsAvailable())
	{
		return;
	}

	TArray<FSourceControlStateRef> States;

	// Grab all locked files.
	States = GetCachedStateByPredicate(
		[](const FSourceControlStateRef& State)
		{
			return State->IsCheckedOut();
		}
	);

	// Update their state to see if they're modified or not.
	if (States.Num() > 0)
	{
		TArray<FString> Filenames;
		Filenames.Reserve(States.Num());

		for (const FSourceControlStateRef& State : States)
		{
			Filenames.Add(State->GetFilename());
		}
		
		auto Operation = ISourceControlOperation::Create<FUpdateStatus>();
		Operation->SetForceUpdate(true);

		Execute(Operation, Filenames, EConcurrency::Asynchronous);
	}

	WaitUntilIdle();

	// Grab all locked files that are unchanged.
	States = GetCachedStateByPredicate(
		[](const FSourceControlStateRef& State)
		{
			bool bIsCheckedOut = State->IsCheckedOut();
			bool bIsUnchanged = !State->IsUnknown() && !State->IsModified() && !State->IsAdded() && !State->IsDeleted() && !State->IsConflicted();

			return bIsCheckedOut && bIsUnchanged;
		}
	);

	// Release locks on them.
	if (States.Num() > 0)
	{
		TArray<FString> Filenames;
		Filenames.Reserve(States.Num());

		for (const FSourceControlStateRef& State : States)
		{
			Filenames.Add(State->GetFilename());
		}

		Execute(ISourceControlOperation::Create<FRevert>(), Filenames, EConcurrency::Asynchronous);
	}

	WaitUntilIdle();
}

void FLoreSourceControlProvider::WaitUntilBackedUp()
{
	if (!IsAvailable())
	{
		return;
	}

	const TArray<FSourceControlProjectInfo>& Projects = LoreSourceControlUtils::GetSourceControlProjects();
	if (Projects.Num() > 0)
	{
		for (const FSourceControlProjectInfo& Project : Projects)
		{
			const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(Project.ProjectDirectory);
			const FString BranchId = LoreSourceControlCached::GetBranchId(RepositoryRoot);
			const FString BranchCategory = LoreSourceControlCached::GetBranchCategory(RepositoryRoot, BranchId);

			if (BranchCategory == ID_BranchCategory_Personal)
			{
				auto Operation = ISourceControlOperation::Create<FBranchPush>();
				Operation->SetBranch(BranchId);

				Execute(Operation, TArray<FString>{ RepositoryRoot }, EConcurrency::Asynchronous);
			}
		}
	}
	else
	{
		const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
		const FString BranchId = LoreSourceControlCached::GetBranchId(RepositoryRoot);
		const FString BranchCategory = LoreSourceControlCached::GetBranchCategory(RepositoryRoot, BranchId);

		if (BranchCategory == ID_BranchCategory_Personal)
		{
			auto Operation = ISourceControlOperation::Create<FBranchPush>();
			Operation->SetBranch(BranchId);

			Execute(Operation, TArray<FString>{ RepositoryRoot }, EConcurrency::Asynchronous);
		}
	}


	WaitUntilIdle();
}

void FLoreSourceControlProvider::WaitUntilIdle()
{
	using namespace LoreSourceControlProgress;

	TRACE_CPUPROFILER_EVENT_SCOPE(FLoreSourceControlProvider::WaitUntilIdle);

	check(IsInGameThread());

	if (CommandQueue.Num() > 0)
	{
		const FDateTime Now = FDateTime::UtcNow();

		const int32 Total = CommandQueue.Num();
		const FText Message = FText::Format(
			LOCTEXT("Waiting", "Finishing Revision Control {0}|plural(one=operation,other=operations) before proceeding..."), FText::AsNumber(Total)
		);

		TSharedPtr<FLoreScopedSourceControlProgress> ProgressDialog = MakeShared<FLoreScopedSourceControlProgress>(Message);

		int32 NumBusy = CommandQueue.Num();
		while (NumBusy > 0)
		{
			// Tick the progress dialog.
			ProgressDialog->Tick();

			// Tick the Lore tasks to ensure progress on other work that needs to happen on the main thread.
			// For example: extracting metadata or unlinking packages.
			TickTasks();

			// Sleep for a bit so we don't busy-wait so much.
			FPlatformProcess::Sleep(0.01f);
			
			// Inspect the command queue to see how many operations are unfinished.
			NumBusy = static_cast<int32>(Algo::CountIf(CommandQueue, [](const FLoreSourceControlCommand* InCommand) { return (InCommand->bExecuteProcessed == 0); } ));
		}

		ProgressDialog.Reset();

		// Tick the command queue now that the progress dialog is cleaned up.
		// This will clear up the CommandQueue and start returning results for the asynchronous operations that happened to be in the queue.
		while (CommandQueue.Num() > 0)
		{
			TickTasks();
			TickInternal();

			FPlatformProcess::Sleep(0.001f);
		}

		const FTimespan Duration = FDateTime::UtcNow() - Now;

		UE_LOGF(LogSourceControl, Log, "Waited %ls on Revision Control.", *Duration.ToString(TEXT("%m.%s:%f")));
	}
}

TSharedRef<FLoreSourceControlState, ESPMode::ThreadSafe> FLoreSourceControlProvider::GetStateInternal(const FString& Filename)
{
	TSharedRef<FLoreSourceControlState, ESPMode::ThreadSafe>* State = StateCache.Find(Filename);
	if (State != NULL)
	{
		// Found cached item
		return (*State);
	}
	else
	{
		// Cache an unknown state for this item
		TSharedRef<FLoreSourceControlState, ESPMode::ThreadSafe> NewState = MakeShareable(new FLoreSourceControlState(Filename));
		StateCache.Add(Filename, NewState);
		return NewState;
	}
}

void FLoreSourceControlProvider::UpdateConflictsCache(const TArray<FString>& InNoConflicts, const TArray<FString>& InRemainingConflicts, const TArray<FString>& InUpcomingConflicts)
{
	check(IsInGameThread());

	for (const FString& Filename : InNoConflicts)
	{
		ConflictsRemaining.Remove(Filename);
		ConflictsUpcoming.Remove(Filename);
	}

	for (const FString& Filename : InRemainingConflicts)
	{
		ConflictsRemaining.Emplace(Filename);
	}

	for (const FString& Filename : InUpcomingConflicts)
	{
		ConflictsUpcoming.Emplace(Filename);
	}
}

void FLoreSourceControlProvider::UpdateLockCache(const TArray<FString>& InLocked, const TArray<FString>& InUnlocked, const FString& InOwnerId)
{
	check(IsInGameThread());

	TArray<FString> Files;
	Files.Reserve(InLocked.Num() + InUnlocked.Num());

	// Attempt to update in-place.
	const FString& UserId = LoreSourceControlCached::GetUserId();
	const FString& OwnerId = InOwnerId;
	const FString& OwnerName = FLoreSourceControlModule::Get().GetGuidCache().Get(OwnerId, FString());
	if (!UserId.IsEmpty() && !OwnerId.IsEmpty() && !OwnerName.IsEmpty())
	{
		TArray<FLoreSourceControlState> UpdatedStates;
		UpdatedStates.Reserve(InLocked.Num() + InUnlocked.Num());

		for (const FString& Filename : InUnlocked)
		{
			FLoreSourceControlStateRef State = GetStateInternal(Filename);
			if (State->IsUnknown())
			{
				Files.Emplace(Filename);
			}
			else
			{
				State->bLocked = false;
				State->bLockedByOther = false;
				State->OtherUserLocked.Empty();
				State->OtherUserLockedId.Empty();

				UpdatedStates.Add(*State);
				UpdatedStates.Last().bExtended = true;
			}
		}

		const bool bLockByCurrentUser = OwnerId.Equals(UserId);

		for (const FString& Filename : InLocked)
		{
			FLoreSourceControlStateRef State = GetStateInternal(Filename);
			if (State->IsUnknown())
			{
				Files.Emplace(Filename);
			}
			else
			{
				State->bLocked = bLockByCurrentUser;
				State->bLockedByOther = !bLockByCurrentUser;
				State->OtherUserLocked = !bLockByCurrentUser ? OwnerName : FString();
				State->OtherUserLockedId = !bLockByCurrentUser ? OwnerId : FString();

				UpdatedStates.Add(*State);
				UpdatedStates.Last().bExtended = true;
			}
		}

		if (UpdatedStates.Num() > 0)
		{
			LoreSourceControlTEDS::UpdateEditorDataStorage(UpdatedStates);
		}

		if (UpdatedStates.Num() > 0)
		{
			OnSourceControlStateChanged.Broadcast();
		}
	}
	else
	{
		Files.Append(InLocked);
		Files.Append(InUnlocked);
	}

	// Fallback to updating using FUpdateStatus.
	if (Files.Num() > 0)
	{
		auto Operation = ISourceControlOperation::Create<FUpdateStatus>();
		Operation->SetForceUpdate(true);

		Execute(Operation, Files, EConcurrency::Asynchronous);
	}
}

void FLoreSourceControlProvider::UpdateSavesCache(const TArray<FString>& InModifications, const TArray<FString>& InNoModifications, bool bScheduleBackup)
{
	check(IsInGameThread());

	TSet<FString> RepositoryRoots;
	for (const FString& Filename : InModifications)
	{
		if (LoreSourceControlUtils::IsUnderSourceControlLocation(Filename))
		{
			SavesUpcoming.Emplace(Filename);

			if (bScheduleBackup)
			{
				// A batch can span repositories, so collect the distinct roots and schedule each once below.
				const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(Filename);
				if (!RepositoryRoot.IsEmpty())
				{
					RepositoryRoots.Add(RepositoryRoot);
				}
			}
		}
	}
	for (const FString& RepositoryRoot : RepositoryRoots)
	{
		ScheduleSave(RepositoryRoot);
	}
	for (const FString& Filename : InNoModifications)
	{
		SavesUpcoming.Remove(Filename);
	}
}

void FLoreSourceControlProvider::UpdateSavesCache(const FString& InModification)
{
	check(IsInGameThread());

	if (!InModification.IsEmpty())
	{
		if (LoreSourceControlUtils::IsUnderSourceControlLocation(InModification))
		{
			SavesUpcoming.Emplace(InModification);
		}
	}
}

void FLoreSourceControlProvider::ScheduleSave(const FString& InRepositoryRoot)
{
	if (!SaveScheduled.Contains(InRepositoryRoot))
	{
		SaveScheduled.Add(InRepositoryRoot);

		UE_LOGF(LogSourceControl, Verbose, "Async save scheduled.");
	}
}

void FLoreSourceControlProvider::SchedulePush(const FString& InRepositoryRoot, const FString& InBranch)
{
	TPair<FString, FString> Entry = { InRepositoryRoot, InBranch };
	if (!PushScheduled.Contains(Entry))
	{
		PushScheduled.Add(Entry);

		UE_LOGF(LogSourceControl, Verbose, "Async push scheduled for '%ls' on '%ls'.", *InBranch, *FPaths::GetCleanFilename(InRepositoryRoot));
	}
}

void FLoreSourceControlProvider::SchedulePrefetch()
{
	if (ensure(!PrefetchFuture.IsValid()))
	{
		// Resolve locations on the game thread - the source-control module isn't safe to query off-thread.
		TArray<FString> Locations = LoreSourceControlUtils::GetSourceControlLocations();

		PrefetchFuture = Async(EAsyncExecution::ThreadPool,
			[Locations = MoveTemp(Locations)]() -> TArray<FString>
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(FLoreSourceControlProvider::DoPrefetch);

				const FDateTime Start = FDateTime::UtcNow();

				TArray<FString> Files;
				for (const FString& Location : Locations)
				{
					PrefetchCrawlDirectory(Location, Files);
				}

				const FTimespan Taken = FDateTime::UtcNow() - Start;
				UE_LOGF(LogSourceControl, Log, "Prefetch crawl completed - took %ls.", *Taken.ToString(TEXT("%m.%s:%f")));

				return Files;
			}
		);

		bLorePrefetched = true;
	}
}

void FLoreSourceControlProvider::OnPreSavePackageWithContextEvent(UPackage*, FObjectPreSaveContext)
{
	WaitUntilAsynchronousSaveCompleted();
}

void FLoreSourceControlProvider::OnPackageSavedWithContextEvent(const FString&, UPackage* InPackage, FObjectPostSaveContext)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
	ScheduleSave(RepositoryRoot);

	const FString PackageFilename = SourceControlHelpers::PackageFilename(InPackage);
	UpdateSavesCache(PackageFilename);
}

void FLoreSourceControlProvider::OnPreSaveWorldWithContext(class UWorld*, FObjectPreSaveContext)
{
	WaitUntilAsynchronousSaveCompleted();
}

void FLoreSourceControlProvider::OnPostSaveWorldWithContext(class UWorld*, FObjectPostSaveContext)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
	ScheduleSave(RepositoryRoot);
}

void FLoreSourceControlProvider::OnPreSaveExternalActors(class UWorld*)
{
	WaitUntilAsynchronousSaveCompleted();
}

void FLoreSourceControlProvider::OnPostSaveExternalActors(class UWorld*)
{
	const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(LoreSourceControlUtils::GetSourceControlProjectDir());
	ScheduleSave(RepositoryRoot);
}

void FLoreSourceControlProvider::OnAssetsPreDelete(const TArray<UObject*>& InObjects)
{
	WaitUntilAsynchronousSaveCompleted();

	for (const UObject* Object : InObjects)
	{
		if (const UPackage* Package = Object->GetPackage())
		{
			const FString PackageFilename = SourceControlHelpers::PackageFilename(Package);
			UpdateSavesCache(PackageFilename);
		}
	}
}

void FLoreSourceControlProvider::OnPreDestructiveAssetAction(FOnPreDestructiveAssetActionArgs&)
{
	WaitUntilAsynchronousSaveCompleted();
}

#undef LOCTEXT_NAMESPACE
