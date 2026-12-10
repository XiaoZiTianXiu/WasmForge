// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ILoreSourceControlWorker.h"
#include "ISourceControlModule.h"
#include "LoreSourceControlState.h"
#include "EngineAnalytics.h"
#include "Memory/SharedBuffer.h"
#include "SourceControlOperations.h"

#define URCV2_ANALYTICS 1

struct FRepositoryInputContext
{
	/** Path to the root of the Lore repository */
	FString RepositoryRoot;

	/** Files to perform this operation on */
	TArray<FString> Files;

	/** Files to save this operation to a personal branch */
	TArray<FString> FilesToSave;

	/** The source control operation being executed */
	TSharedRef<const class ISourceControlOperation, ESPMode::ThreadSafe> Operation;

	/** If true, the source control command is executed synchronous */
	bool bSynchronous = false;

	/** TMap requirement */
	friend FORCEINLINE uint32 GetTypeHash(const FRepositoryInputContext& InContext)
	{
		return GetTypeHash(InContext.RepositoryRoot);
	}

	/** TMap requirement */
	friend FORCEINLINE bool operator==(const FRepositoryInputContext& A, const FRepositoryInputContext& B)
	{
		return A.RepositoryRoot == B.RepositoryRoot;
	}
};

struct FRepositoryOutputContextDefault
{
	/** Files affected by the worker */
	TSet<FString> AffectedFiles;

	/** Info message storage */
	TArray<FString> InfoMessages;

	/** Warning message storage */
	TArray<FString> WarningMessages;

	/** Potential error message storage */
	TArray<FString> ErrorMessages;

	/** Additional arbitrary information attached to the command */
	TArray<FString> Tags;

#if URCV2_ANALYTICS
	/** Additional analytics labels */
	TArray<FAnalyticsEventAttribute> Labels;
#endif

	/** If true, the source control command was cancelled */
	bool bCommandCancelled = false;

	/** If true, the source control command succeeded */
	bool bCommandSuccessful = false;

	/** If true, the source control command encountered conflicts that need to be resolved using the conflict dialog */
	bool bConflictResolution = false;

	/** If true, the remote is not available */
	bool bRemoteNotAvailable = false;

	/** If true, the remote is not authorized */
	bool bRemoteNotAuthorized = false;
};

struct FRepositoryOutputContextWithStates : public FRepositoryOutputContextDefault
{
	/** States for results */
	TArray<FLoreSourceControlState> States;
};

struct FRepositoryOutputContextGetSubmittedChangelists : public FRepositoryOutputContextDefault
{
	/** Revisions for results */
	TArray<FLoreSourceControlSnapshotRef> Revisions;
};

struct FRepositoryOutputContextCheckIn : public FRepositoryOutputContextWithStates
{
	/** Success message set on the operation */
	FText SuccessMessage;
};

struct FRepositoryOutputContextSyncPreview : public FRepositoryOutputContextWithStates
{
	/** Transfer size set on the operation */
	int64 TransferSize = 0;
};

struct FRepositoryOutputContextGetChangelistDetails : public FRepositoryOutputContextDefault
{
	/** Changelist details set on the operation */
	TArray<TMap<FString, FString>> ChangelistDetails;
};

struct FRepositoryOutputContextGetChangedFiles : public FRepositoryOutputContextDefault
{
	/** Changed files set on the operation */
	TArray<FGetChangedFiles::FChangedFile> ChangedFiles;
};

struct FRepositoryOutputContextGetWorkspaceRevision : public FRepositoryOutputContextDefault
{
	/** Workspace revision set on the operation */
	FString Revision;
};

struct FRepositoryOutputContextCompareRevisions : public FRepositoryOutputContextDefault
{
	/** Order set on the operation */
	FCompareRevisions::EOrder Order = FCompareRevisions::EOrder::Same;
};

struct FRepositoryOutputContextWhere : public FRepositoryOutputContextDefault
{
	/** Local and remote paths set on the operation */
	TArray<FWhere::FileInfo> Files;
};

struct FRepositoryOutputContextGetSnapshotFileList : public FRepositoryOutputContextDefault
{
	/** Assets list set on the operation */
	TArray<FLoreSourceControlAssetRef> AssetsList;
};

struct FRepositoryOutputContextRestore : public FRepositoryOutputContextWithStates
{
	/** Files checked out by other users */
	TArray<FString> CheckedOutFiles;
};

struct FRepositoryOutputContextBranchList : public FRepositoryOutputContextDefault
{
	/** Branch name by branch id, set on the operation */
	TMap<FString, FString> Branches;
};

struct FRepositoryOutputContextBranchInfo : public FRepositoryOutputContextDefault
{
	/** Branch info set on the operation */
	FLoreSourceControlBranchPtr BranchInfo;
};

struct FRepositoryOutputContextDownloadFile : public FRepositoryOutputContextDefault
{
	/** Downloaded file data (filename -> buffer) */
	TMap<FString, FSharedBuffer> FileData;
};

struct FRepositoryOutputContextGetFile : public FRepositoryOutputContextDefault
{
	/** Path the requested revision was written to */
	FString PackageFilename;
};

/** Measure operations. */
template <typename TWorkerOutputType = FRepositoryOutputContextDefault>
class FLoreTimedWorker : public ILoreSourceControlWorker
{
public:
	typedef TWorkerOutputType FRepositoryOutputContext;
	typedef TMap<FRepositoryInputContext, FRepositoryOutputContext> FRepositoryContextMap;

public:
	/** ILoreSourceControlWorker interface (partial) */
	virtual void PreExecute(class FLoreSourceControlCommand& InCommand) override final;
	virtual bool Execute(class FLoreSourceControlCommand& InCommand) override final;
	virtual bool PostExecute(class FLoreSourceControlCommand& InCommand) override final;

protected:
	/** Functions that build inputs for multi repository operations */
	virtual void BuildInputs(class FLoreSourceControlCommand& InCommand) final;
	/** Functions that merge outputs for multi repository operations */
	virtual void MergeToWorker(class FLoreSourceControlCommand& InCommand) final;
	virtual void MergeToCommand(class FLoreSourceControlCommand& InCommand) final;
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) {}; // InContexts is non-const to allow MoveTemp.

public:
	/** Functions that actually do the work and whose time is measured. Can be executed on another thread. */
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) = 0;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) = 0;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) = 0;

protected:
	/** Whether controllers need to be updated */
	bool bUpdateBranchExplorer = false;
	bool bUpdateBranchHistory = false;

private:
#if URCV2_ANALYTICS
	/** Analytics labels */
	TArray<FAnalyticsEventAttribute> Labels;

	/** Analytics information */
	FTimespan DurationPreExecute;
	FTimespan DurationExecute;
	FTimespan DurationPostExecute;
#endif // URCV2_ANALYTICS

private:
	/** The input / output of the operation per-repository */
	FRepositoryContextMap RepositoryContexts;
};

/** Connect to the source control. */
class FLoreConnectWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreConnectWorker() { bCanAutoMultiplexAll = true;	bCanPartiallySucceed = true; };
	virtual ~FLoreConnectWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;

private:
	bool Migrate(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext, FText& OutError);
};

/** Check out a set of files. */
class FLoreCheckOutWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreCheckOutWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreCheckOutWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Commit (check-in) a set of files. */
class FLoreCheckInWorker : public FLoreTimedWorker<FRepositoryOutputContextCheckIn>
{
public:
	virtual ~FLoreCheckInWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Add an untracked file to source control. */
class FLoreMarkForAddWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreMarkForAddWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreMarkForAddWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Delete a file and remove it from source control. */
class FLoreDeleteWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreDeleteWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreDeleteWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;

protected:
	bool bAutoCheckoutEnabled = false;
};

/** Revert any change to a file to its state on the local depot. */
class FLoreRevertWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreRevertWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreRevertWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Copy a file from source to destination. */
class FLoreCopyWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreCopyWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreCopyWorker() = default;
	// ILoreSourceControlWorker interface
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Preview synchronize to a specified revision. */
class FLoreSyncPreviewWorker : public FLoreTimedWorker<FRepositoryOutputContextSyncPreview>
{
public:
	FLoreSyncPreviewWorker() { bCanAutoMultiplexAll = true; bCanPartiallySucceed = true; };
	virtual ~FLoreSyncPreviewWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Synchronize to a specified revision. */
class FLoreSyncWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreSyncWorker() { bCanAutoMultiplexAll = true; bCanPartiallySucceed = true; };
	virtual ~FLoreSyncWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Get source control status of files. */
class FLoreUpdateStatusWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreUpdateStatusWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreUpdateStatusWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Get source control list of submitted revisions. */
class FLoreGetSubmittedChangelistsWorker : public FLoreTimedWorker<FRepositoryOutputContextGetSubmittedChangelists>
{
public:
	virtual ~FLoreGetSubmittedChangelistsWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Get source control changelist information. */
class FLoreGetChangelistDetailsWorker : public FLoreTimedWorker<FRepositoryOutputContextGetChangelistDetails>
{
public:
	FLoreGetChangelistDetailsWorker() { bCanExecuteInParallel = true; };
	virtual ~FLoreGetChangelistDetailsWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** List the files that changed between two revisions. */
class FLoreGetChangedFilesWorker : public FLoreTimedWorker<FRepositoryOutputContextGetChangedFiles>
{
public:
	FLoreGetChangedFilesWorker() { bCanExecuteInParallel = true; };
	virtual ~FLoreGetChangedFilesWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Get the revision the workspace is synced to. */
class FLoreGetWorkspaceRevisionWorker : public FLoreTimedWorker<FRepositoryOutputContextGetWorkspaceRevision>
{
public:
	FLoreGetWorkspaceRevisionWorker() { bCanExecuteInParallel = true; };
	virtual ~FLoreGetWorkspaceRevisionWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Compare two revisions to know which one is older. */
class FLoreCompareRevisionsWorker : public FLoreTimedWorker<FRepositoryOutputContextCompareRevisions>
{
public:
	FLoreCompareRevisionsWorker() { bCanExecuteInParallel = true; };
	virtual ~FLoreCompareRevisionsWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Map local files to their remote paths, which for Lore are the local paths. */
class FLoreWhereWorker : public FLoreTimedWorker<FRepositoryOutputContextWhere>
{
public:
	FLoreWhereWorker() { bCanExecuteInParallel = true; };
	virtual ~FLoreWhereWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Clone a project repository into a directory. */
class FLoreCloneWorker : public FLoreTimedWorker<>
{
public:
	virtual ~FLoreCloneWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Prepare a cloned project repository for use at a given branch and revision. */
class FLorePrepareWorker : public FLoreTimedWorker<>
{
public:
	virtual ~FLorePrepareWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Query the server for files matching a prefix. */
class FLoreGetFileListWorker : public FLoreTimedWorker<>
{
public:
	virtual ~FLoreGetFileListWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Write one file at one revision to a scratch location. */
class FLoreGetFileWorker : public FLoreTimedWorker<FRepositoryOutputContextGetFile>
{
public:
	FLoreGetFileWorker() { bCanExecuteInParallel = true; };
	virtual ~FLoreGetFileWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Resolves conflicting files using the 'mine' version. */
class FLoreResolveMineWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreResolveMineWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreResolveMineWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Resolves conflicting files using the 'theirs' version. */
class FLoreResolveTheirsWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreResolveTheirsWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreResolveTheirsWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Marks mergeable conflicting files resolved once their conflict markers are gone; other files need ResolveMine or ResolveTheirs. */
class FLoreResolveWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreResolveWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreResolveWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Concludes conflict resolution (if possible). */
class FLoreResolveCompleteWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreResolveCompleteWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreResolveCompleteWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Query the server for a list of files changed in a revision. */
class FLoreGetSnapshotFileListWorker : public FLoreTimedWorker<FRepositoryOutputContextGetSnapshotFileList>
{
public:
	FLoreGetSnapshotFileListWorker() { bCanExecuteInParallel = true; };
	virtual ~FLoreGetSnapshotFileListWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Restore the synced revision as the latest one. */
class FLoreRestoreWorker : public FLoreTimedWorker<FRepositoryOutputContextRestore>
{
public:
	FLoreRestoreWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreRestoreWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;

private:
	bool OptionalSwitchToParentBranch(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext, FString& OutBranchToRestore, FString& OutBranchToMerge);
	bool OptionalSwitchToPersonalBranch(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext, const FString& InBranchToRestore, const FString& InBranchToMerge, bool bMerge = false);
};

/** Unlock files checked out by other users. */
class FLoreUnlockWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	FLoreUnlockWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreUnlockWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Save files without checking in. */
class FLoreSaveWorker : public FLoreTimedWorker<>
{
public:
	FLoreSaveWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreSaveWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Push a branch. */
class FLoreBranchPushWorker : public FLoreTimedWorker<>
{
public:
	FLoreBranchPushWorker() { bCanAutoMultiplexAll = true; };
	virtual ~FLoreBranchPushWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Delete a branch. */
class FLoreBranchDeleteWorker : public FLoreTimedWorker<>
{
public:
	virtual ~FLoreBranchDeleteWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Restore an archived branch. */
class FLoreBranchRestoreWorker : public FLoreTimedWorker<>
{
public:
	virtual ~FLoreBranchRestoreWorker() = default;
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Invoke a LoreLib function. */
class FLoreInvokeWorker : public FLoreTimedWorker<>
{
public:
	virtual ~FLoreInvokeWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Get list of branches. */
class FLoreBranchListWorker : public FLoreTimedWorker<FRepositoryOutputContextBranchList>
{
public:
	virtual ~FLoreBranchListWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Get info on a a branch. */
class FLoreBranchInfoWorker : public FLoreTimedWorker<FRepositoryOutputContextBranchInfo>
{
public:
	virtual ~FLoreBranchInfoWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Create a new branch. */
class FLoreBranchCreateWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	virtual ~FLoreBranchCreateWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Switch to another branch */
class FLoreBranchSwitchWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	virtual ~FLoreBranchSwitchWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Preview switch to another branch */
class FLoreBranchSwitchPreviewWorker : public FLoreTimedWorker<FRepositoryOutputContextDefault>
{
public:
	virtual ~FLoreBranchSwitchPreviewWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Merge target into current branch */
class FLoreBranchMergeWorker : public FLoreTimedWorker<FRepositoryOutputContextWithStates>
{
public:
	virtual ~FLoreBranchMergeWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
};

/** Preview merging target into current branch */
class FLoreBranchMergePreviewWorker : public FLoreTimedWorker<FRepositoryOutputContextDefault>
{
public:
	virtual ~FLoreBranchMergePreviewWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};

/** Download files at the latest remote head revision (engine's FDownloadFile op). */
class FLoreDownloadFileWorker : public FLoreTimedWorker<FRepositoryOutputContextDownloadFile>
{
public:
	FLoreDownloadFileWorker() { bCanExecuteInParallel = true; bCanAutoMultiplexAll = true; };
	virtual ~FLoreDownloadFileWorker() {}
	/** ILoreSourceControlWorker interface */
	virtual FName GetName() const override;
	virtual void PreExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool ExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	virtual bool PostExecuteRepository(const FRepositoryInputContext& InContext, FRepositoryOutputContext& OutContext) override;
	/** FLoreTimedWorker interface */
	virtual void MergeToOperation(class FLoreSourceControlCommand& InCommand, FRepositoryContextMap& InContexts) override;
};
