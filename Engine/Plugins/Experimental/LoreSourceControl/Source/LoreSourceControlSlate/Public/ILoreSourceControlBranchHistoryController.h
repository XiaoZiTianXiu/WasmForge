// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "ILoreSourceControlBranchHistoryController.generated.h"

/** Forward Declarations */
struct EVisibility;
struct FSlateBrush;
class FReply;
class ILoreSourceControlBranchHistoryController;
class SWidget;

/** The data associated with each snapshot */
struct FLoreSourceControlBranchHistoryData
{
	struct FLoreSourceControlUser
	{
		/** The Id of the snapshot creator */
		FString Id;
		FString DisplayName;
	};

	/** The revision id associated with the snapshot */
	FString Id;
	/** The branch id associated with the snapshot */
	FString BranchId;
	/** The revision id this snapshot follows */
	FString ParentId;
	/** The sequence number associated with the snapshot */
	uint64 Sequence;
	/** The description associated with the snapshot */
	FString Message;
	/** The compatibility version associated with the snapshot, if any */
	FString CompatibilityVersion;
	/** The snapshot creator */
	FLoreSourceControlUser CreatedBy;
	/** The UTC snapshot creation date */
	FDateTime CreatedAt;
	/** The size of the snapshot */
	uint64 Size;
	/** The Sequence number this snapshot was promoted from, if any */
	uint64 PromotedFromSequence;
	/** Whether this snapshot has been skipped */
	bool bIsSkipped;
	/** Whether this snapshot is compatible */
	bool bIsCompatible;
};

/** The resolve state for the asset */
enum class EAssetState : uint8
{
	Unknown,
	Added,
	Removed,
	Modified,
};

/** The data associated with each asset */
struct FLoreSourceControlSnapshotAssetsData
{
	/** The name of the asset */
	FString AssetName;
	/** The class of the asset */
	FString AssetClass;
	/** The relative File Path of the asset */
	FString RelativeFilePath;
	/** The absolute File Path of the asset */
	FString AbsoluteFilePath;
	/** The state of the asset (modified, deleted, added) */
	EAssetState State;
	/** The size of the asset */
	uint64 Size;
};

/** The context object for branch history asset list's right-click context menu */
UCLASS(MinimalAPI)
class USourceControlBranchHistoryWidgetContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<ILoreSourceControlBranchHistoryController> Controller;

public:
	struct HoveredItem
	{
		FString FileName;
		FString RevisionNumber;
		FString RevisionId;
	};

	HoveredItem Item;
};

/** Delegate broadcast when branch history has changed */
DECLARE_MULTICAST_DELEGATE_OneParam(FLoreSourceControlBranchHistoryChanged, const TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>&);
/** Delegate broadcast when the map associating snapshots to their list of affected assets has changed */
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlSnapshotAssetsListMapChanged, const FString& /*RepositoryRoot*/, const FString& /*Revision*/);

class ILoreSourceControlBranchHistoryController : public TSharedFromThis<ILoreSourceControlBranchHistoryController>
{
public:
	virtual ~ILoreSourceControlBranchHistoryController() = default;

public:
	/** Requests a refresh of the current branch history. */
	virtual void Refresh() = 0;

	/** Gets the local branch information */
	virtual FString GetLocalRepositoryRoot() const = 0;
	virtual FString GetLocalBranchId() const = 0;
	virtual FString GetLocalBranchName() const = 0;
	virtual FString GetLocalBranchPoint() const = 0;

	/** Gets the inspecting branch information */
	virtual FString GetInspectingRepositoryRoot() const = 0;
	virtual FString GetInspectingBranchId() const = 0;
	virtual FString GetInspectingBranchName() const = 0;
	virtual FString GetInspectingBranchPoint() const = 0;

	/** Gets the repository roots list */
	virtual TArray<FString> GetRepositoryRoots() const = 0;

	/** Gets the branch names list */
	virtual TArray<FString> GetBranchNames() const = 0;

	/** Gets the local snapshot id */
	virtual FString GetLocalSnapshotId() const = 0;

	/** Gets the latest snapshot id */
	virtual FString GetLatestSnapshotId() const = 0;

	/** Gets the local snapshot sequence */
	virtual uint64 GetLocalSnapshotSequence(const FString& InRepositoryRoot) const = 0;

	/** Gets the latest snapshot sequence */
	virtual uint64 GetLatestSnapshotSequence() const = 0;

	/** Gets the selected date filter */
	virtual uint32 GetSelectedDateFilter() const = 0;

	/** Gets the name of the given branch id */
	virtual FString GetBranchName(const FString& InBranch) = 0;

	/** Get the parent id of the given branch id */
	virtual FString GetParentBranchId(const FString& InBranch) = 0;

	/** Gets the display name of the user who created the given branch id */
	virtual FString GetBranchCreatorName(const FString& InBranch) = 0;

	/** Gets the id of the user who created the given branch id */
	virtual FString GetBranchCreatorId(const FString& InBranch) = 0;

	/** Gets the branch's remote head id */
	virtual FString GetBranchRemoteHead(const FString& InBranch) = 0;

	/** Get the number of conflicts remaining */
	virtual int32 GetNumConflictsRemaining() const = 0;

	/** Gets whether the repository being inspected is in a 'rewound' state */
	virtual bool IsRewound() = 0;

	/** Gets whether the given repository is in a 'rewound' state */
	virtual bool IsRepositoryRewound(const FString& InRepositoryRoot) const = 0;

	/** Gets whether the given repository holds changes that have not been checked in */
	virtual bool IsRepositoryModified(const FString& InRepositoryRoot) const = 0;

	/** Gets whether the snapshots list is being requested */
	virtual bool IsBranchSnapshotsLoading() const = 0;

	/** Gets whether the revision is a boundary snapshot between skipped and non-skipped snapshots */
	virtual bool IsBoundarySnapshot(const FString& InRevision) = 0;

	/** Requests the list of affected assets for a snapshot of a repository, inspected or not */
	virtual void RequestAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) = 0;

	/** Requests the date filter to change */
	virtual void RequestDateFilterChange(uint32 InDateFilter) = 0;

	/** Gets the list of affected assets in a snapshot of a repository, if available */
	virtual const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>& GetAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) = 0;

	/** Gets the number of assets added / removed / modified in a snapshot of a repository */
	virtual uint32 GetNumAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) = 0;

	/** Gets the number bytes added / modified in a snapshot of a repository */
	virtual uint64 GetNumBytesForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) = 0;

	/** Gets the number of date filters */
	virtual uint32 GetNumDateFilters() = 0;

	/** Gets the asset type from the asset definition associated with the asset */
	virtual FString GetAssetType(const FString& InAssetClass) = 0;

	/** Gets the description for the date filter */
	virtual FText GetDateFilterText(uint32 InDateFilter) = 0;

	/** Request next revisions page */
	virtual bool RequestNextRevisionsPage() = 0;

public:
	/** Called to check if 'Check In Changes' button is allowed to be enabled */
	virtual bool IsCheckInChangesAllowed() = 0;

	/** Called to check if 'Get Latest' button is allowed to be enabled */
	virtual bool IsSyncLatestAllowed() = 0;

	/** Called to check if 'Restore as Latest' button is allowed to be enabled */
	virtual bool IsRestoreAsLatestAllowed() = 0;

public:
	/** Focuses the given file in the view port */
	virtual bool FocusViewport(const FString& File) = 0;

	/** Focuses the given file in the content browser. */
	virtual bool FocusContentBrowser(const FString& File) = 0;

	/** Focuses the given file in the reference viewer. */
	virtual bool FocusReferenceViewer(const FString& File) = 0;

	/** Focuses the given file in the history viewer. */
	virtual bool FocusHistoryViewer(const FString& File) = 0;

	/** Flags */
	virtual bool IsFocusableInViewport(const FString& File) const = 0;
	virtual bool IsFocusableInContentBrowser(const FString& File) const = 0;
	virtual bool IsFocusableInReferenceViewer(const FString& File) const = 0;
	virtual bool IsFocusableInHistoryViewer(const FString& File) const = 0;

public:
	/** Diffs the given file, as it stood at the given revision, against the revision preceding it */
	virtual bool DiffAgainstPreviousRevision(const FString& File, const FString& RevisionId) = 0;

	/** Diffs the given file, as it stood at the given revision, against the copy in the workspace */
	virtual bool DiffAgainstWorkspace(const FString& File, const FString& RevisionId) = 0;

	/** Flags */
	virtual bool IsDiffableAgainstPreviousRevision(const FString& File, const FString& RevisionId) const = 0;
	virtual bool IsDiffableAgainstWorkspace(const FString& File, const FString& RevisionId) const = 0;

public:
	/** Called when the 'Check in Changes' button is clicked */
	virtual FReply CheckInChanges() = 0;

	/** Called when the 'Get Latest' button is clicked */
	virtual FReply SyncLatest() = 0;

	/** Called when a 'Rewind to' button is clicked */
	virtual FReply SyncTo(const FString& InRevision) = 0;

	/** Called when the 'Restore as Latest' button is clicked, promoting the revision InRepositoryRoot is synced to */
	virtual FReply RestoreAsLatest(const FString& InRepositoryRoot) = 0;

	/** Called to switch to another branch */
	virtual bool SwitchBranch(const FString& InBranchName) = 0;

	/** Checks if a branch switch is possible */
	virtual bool CanSwitchBranch(const FString& InBranchName) const = 0;

public:
	/** Called to change the repository to inspect */
	virtual void InspectRepository(const FString& InRepositoryRoot) = 0;

	/** Called to change the branch to inspect */
	virtual void InspectBranch(const FString& InBranchName) = 0;

public:
	/** Register listeners */
	virtual FDelegateHandle RegisterSourceControlBranchHistoryChanged(const FLoreSourceControlBranchHistoryChanged::FDelegate& SourceControlBranchHistoryChanged) = 0;
	virtual FDelegateHandle RegisterSourceControlSnapshotAssetsListMapChanged(const FLoreSourceControlSnapshotAssetsListMapChanged::FDelegate& SourceControlSnapshotAssetsListMapChanged) = 0;

	/** Unregister listeners */
	virtual void UnregisterSourceControlBranchHistoryChanged(FDelegateHandle Handle) = 0;
	virtual void UnregisterSourceControlSnapshotAssetsListMapChanged(FDelegateHandle Handle) = 0;
};
