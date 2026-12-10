// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISourceControlProvider.h"
#include "ILoreSourceControlWorker.h"
#include "SourceControlOperations.h"
#include "LoreSourceControlCheckoutStatusCache.h"
#include "Framework/Notifications/NotificationManager.h"

#include <atomic>

class FLoreSourceControlCommand;
class FLoreSourceControlState;
class FJsonValue;

struct FOnPreDestructiveAssetActionArgs;

DECLARE_DELEGATE_RetVal(FLoreSourceControlWorkerRef, FGetLoreSourceControlWorker)

class FLoreSourceControlProvider : public ISourceControlProvider
{
public:
	/** Constructor */
	FLoreSourceControlProvider() {}

	/** ISourceControlProvider implementation */
	virtual void Init(bool bForceConnection = true) override;
	virtual void Close() override;
	virtual FText GetStatusText() const override;
	virtual TMap<EStatus, FString> GetStatus() const override;
	virtual TMap<EStatus, FString> GetStatus(const FString& InPath) const override;
	virtual bool IsAvailable() const override;
	virtual bool IsEnabled() const override;
	virtual const FName& GetName(void) const override;
	virtual bool QueryStateBranchConfig(const FString& ConfigSrc, const FString& ConfigDest) override { return false; }
	virtual void RegisterStateBranches(const TArray<FString>& BranchNames, const FString& ContentRoot) override {}
	virtual int32 GetStateBranchIndex(const FString& BranchName) const override { return INDEX_NONE; }
	virtual bool GetStateBranchAtIndex(int32 BranchIndex, FString& OutBranchName) const override { return false; }
	virtual ECommandResult::Type GetState(const TArray<FString>& InFiles, TArray<FSourceControlStateRef>& OutState, EStateCacheUsage::Type InStateCacheUsage) override;
	virtual ECommandResult::Type GetState(const TArray<FSourceControlChangelistRef>& InChangelists, TArray<FSourceControlChangelistStateRef>& OutState, EStateCacheUsage::Type InStateCacheUsage) override;
	virtual TArray<FSourceControlStateRef> GetCachedStateByPredicate(TFunctionRef<bool(const FSourceControlStateRef&)> Predicate) const override;
	virtual FDelegateHandle RegisterSourceControlStateChanged_Handle(const FSourceControlStateChanged::FDelegate& SourceControlStateChanged) override;
	virtual void UnregisterSourceControlStateChanged_Handle(FDelegateHandle Handle) override;
	virtual ECommandResult::Type Execute(const FSourceControlOperationRef& InOperation, FSourceControlChangelistPtr InChangelist, const TArray<FString>& InFiles, EConcurrency::Type InConcurrency = EConcurrency::Synchronous, const FSourceControlOperationComplete& InOperationCompleteDelegate = FSourceControlOperationComplete()) override;
	virtual bool CanExecuteOperation(const FSourceControlOperationRef& InOperation) const override;
	virtual bool CanCancelOperation(const FSourceControlOperationRef& InOperation) const override;
	virtual void CancelOperation(const FSourceControlOperationRef& InOperation) override;
	virtual bool UsesLocalReadOnlyState() const override;
	virtual bool UsesChangelists() const override;
	virtual bool UsesUncontrolledChangelists() const override;
	virtual bool UsesCheckout() const override;
	virtual bool UsesFileRevisions() const override;
	virtual bool UsesSnapshots() const override;
	virtual bool UsesSoftRevertOnDelete() const override;
	virtual bool AllowsDiffAgainstDepot() const override;
	virtual TOptional<bool> HasChangesToSync() const override;
	virtual TOptional<bool> HasChangesToCheckIn() const override;
	virtual void Tick() override;
	virtual TArray< TSharedRef<class ISourceControlLabel> > GetLabels(const FString& InMatchingSpec) const override;
	virtual TArray<FSourceControlChangelistRef> GetChangelists(EStateCacheUsage::Type InStateCacheUsage) override;
#if SOURCE_CONTROL_WITH_SLATE
	virtual TSharedRef<class SWidget> MakeSettingsWidget() const override;
#endif // SOURCE_CONTROL_WITH_SLATE

	/** Allow calls to all ISourceControlProvider::Execute variants */
	using ISourceControlProvider::Execute;

	/** Remove a named file from the state cache */
	bool RemoveFileFromCache(const FString& Filename);

	/** Helper function used to update state cache */
	TSharedRef<FLoreSourceControlState, ESPMode::ThreadSafe> GetStateInternal(const FString& Filename);

	/**
	 * Register a worker with the provider.
	 * This is used internally so the provider can maintain a map of all available operations.
	 */
	void RegisterWorker(const FName& InName, const FGetLoreSourceControlWorker& InDelegate);

public:
	/** Returns number of conflicts remaining */
	int32 GetNumConflictsRemaining() const { return ConflictsRemaining.Num(); }
	TArray<FString> GetCachedConflictsRemaining() const;

	/** Returns number of conflicts upcoming */
	int32 GetNumConflictsUpcoming() const { return ConflictsUpcoming.Num(); }
	TArray<FString> GetCachedConflictsUpcoming() const;

	/** Returns number of saves upcoming */
	int32 GetNumSavesUpcoming() const { return SavesUpcoming.Num(); }
	TArray<FString> GetCachedSavesUpcoming() const;

	/** Update the conflicts cache */
	void UpdateConflictsCache(const TArray<FString>& InNoConflicts, const TArray<FString>& InRemainingConflicts, const TArray<FString>& InUpcomingConflicts);

	/**
	 * Update the saves cache.
	 * @param	bScheduleBackup		Also schedule an automatic backup for the repositories owning InModifications.
	 *								Only pass true for changes that represent an actual save.
	 */
	void UpdateSavesCache(const TArray<FString>& InModifications, const TArray<FString>& InNoModifications, bool bScheduleBackup = false);
	void UpdateSavesCache(const FString& InModification);

	/** Update the state cache with lock info */
	void UpdateLockCache(const TArray<FString>& InLocked, const TArray<FString>& InUnlocked, const FString& InOwnerId);

private:
	/** Handlers for package saves */
	void OnPreSavePackageWithContextEvent(UPackage*, FObjectPreSaveContext);
	void OnPackageSavedWithContextEvent(const FString&, UPackage*, FObjectPostSaveContext);
	void OnPreSaveWorldWithContext(class UWorld*, FObjectPreSaveContext);
	void OnPostSaveWorldWithContext(class UWorld*, FObjectPostSaveContext);
	void OnPreSaveExternalActors(class UWorld*);
	void OnPostSaveExternalActors(class UWorld*);
	void OnAssetsPreDelete(const TArray<UObject*>&);
	void OnPreDestructiveAssetAction(FOnPreDestructiveAssetActionArgs&);

	/** Helper function for Execute() */
	TSharedPtr<class ILoreSourceControlWorker, ESPMode::ThreadSafe> CreateWorker(const FSourceControlOperationRef& InOperation, const TArray<FString>& InFiles) const;

	/**
	 * Helper function for running command 'synchronously'.
	 * This really doesn't execute synchronously; rather it adds the command to the queue & does not return until
	 * the command is completed.
	 */
	ECommandResult::Type ExecuteSynchronousCommand(FLoreSourceControlCommand& InCommand);

	/** Issue a command asynchronously if possible */
	ECommandResult::Type IssueCommand(FLoreSourceControlCommand& InCommand);

	/** Wait until prefetch completed */
	void WaitUntilAsynchronousPrefetchCompleted();

	/** Wait until all commands have finished executing if an asynchronous I/O operation is busy */
	void WaitUntilAsynchronousSaveCompleted();

	/** Wait until all update status operations have finished */
	void WaitUntilAsynchronousUpdatesCompleted();

	/** Wait until all locks on unchanged files are released */
	void WaitUntilUnchangedLocksReleased();

	/** Wait until all changes on personal branch are backed up */
	void WaitUntilBackedUp();

	/** Wait until all commands have finished executing */
	void WaitUntilIdle();

	/** Schedule a save operation to be executed in the background */
	void ScheduleSave(const FString& InRepositoryRoot);

	/** Schedule a push operation to be executed in the background */
	void SchedulePush(const FString& InRepositoryRoot, const FString& InBranch);

	/** Schedule a prefetch operation to be executed in the background */
	void SchedulePrefetch();

	/** Ticks tasks progress */
	void TickTasks();

	/** Ticks internal progress */
	void TickInternal();

	/** Ticks prefetch operation */
	void TickPrefetch();

	/** Update SourceControlCvars necessary for Lore */
	void UpdateCVars(const bool bInIsLore);

	/** Update the cached source control projects, locations and repositories */
	void UpdateSourceControlProjects();

private:
	/** For delegate handlers */
	void RegisterHandlers();
	void UnregisterHandlers();

	/** Flags the cached source control projects for refresh on the next tick */
	void OnCustomProjectsChanged();
	void OnMountedContentChanged(const FString& InAssetPath, const FString& InContentPath);

	bool bHandlersRegistered = false;

private:
	/** Is Lore project found */
	bool bLoreProjectFound = false;

	/** Is Lore server undergoing maintenance */
	bool bLoreServerMaintenance = false;

	/** Is Lore logged in */
	bool bLoreLoggedIn = false;

	/** Is Lore prefetch done */
	bool bLorePrefetched = false;

	/** Is content changed */
	std::atomic<bool> bContentChanged = false;

	/** Lore login error */
	FString LoginError;

	/** State cache */
	TMap<FString, TSharedRef<FLoreSourceControlState, ESPMode::ThreadSafe>> StateCache;

	/** Conflicts cache */
	TSet<FString> ConflictsRemaining;
	TSet<FString> ConflictsUpcoming;

	/** Saves cache */
	TSet<FString> SavesUpcoming;

	/** The currently registered source control operations */
	TMap<FName, FGetLoreSourceControlWorker> WorkersMap;

	/** Queue for commands given by the main thread */
	TArray<FLoreSourceControlCommand*> CommandQueue;

	/** For notifying when the source control states in the cache have changed */
	FSourceControlStateChanged OnSourceControlStateChanged;

private:
	/** Whether any save operations are scheduled */
	TSet<FString> SaveScheduled;

	/** Whether any push operations are scheduled on root / branch */
	TSet<TPair<FString, FString>> PushScheduled;

	/** Whether any update status operations are scheduled on root */
	TSet<FString> InitialStatusScheduled;

	/** Whether any update status operations are performed on location */
	TSet<FString> InitialStatusPerformed;

	/** Whether a save operation is going on */
	int32 NumOngoingSaves = 0;

	/** Whether a push operation is going on */
	int32 NumOngoingPushes = 0;

	/** Whether an update status operation is going */
	int32 NumOngoingUpdates = 0;

	/** Time when the last command was processed */
	FDateTime TimeLastCommandProcessed;

	/** Task for async prefetch operation */
	TFuture<TArray<FString>> PrefetchFuture;
};

/** Internal-only source control operation for retrieving the assets delta list for a snapshot. */
class FLoreGetSnapshotFileList : public FSourceControlOperationBase
{
public:
	// ISourceControlOperation interface
	virtual FName GetName() const override
	{
		return "GetSnapshotFileList";
	}

	virtual FText GetInProgressString() const override
	{
		return NSLOCTEXT("SourceControl", "SourceControl_GetSnapshotFileList", "Getting delta list for revision in Revision Control...");
	}

	void SetTargetSnapshot(FString&& InSnapshot)
	{
		TargetSnapshot = MoveTemp(InSnapshot);
	}

	const FString& GetTargetSnapshot() const
	{
		return TargetSnapshot;
	}

	void SetTargetMetadataRequested(bool bInTargetMetadataRequested)
	{
		bTargetMetadataRequested = bInTargetMetadataRequested;
	}

	bool GetTargetMetadataRequested() const
	{
		return bTargetMetadataRequested;
	}

	const TArray<FLoreSourceControlAssetRef>& GetAssetsList() const
	{
		return AssetsList;
	}

	void SetAssetsList(TArray<FLoreSourceControlAssetRef>&& InAssetsList)
	{
		AssetsList = MoveTemp(InAssetsList);
	}

protected:
	/** Target snapshot */
	FString TargetSnapshot;

	/** Target metadata requested */
	bool bTargetMetadataRequested = false;

	/** List of Assets contained in the snapshot delta */
	TArray<FLoreSourceControlAssetRef> AssetsList;
};
