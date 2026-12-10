// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"

/** Keys of the details FBranchInfo reports for a Lore branch. */
namespace ELoreBranchInfoKeys
{
	inline const TCHAR* Id = TEXT("Id");
	inline const TCHAR* Name = TEXT("Name");
	inline const TCHAR* Category = TEXT("Category");
	inline const TCHAR* Parent = TEXT("Parent");
	inline const TCHAR* HeadLocal = TEXT("HeadLocal");
	inline const TCHAR* HeadRemote = TEXT("HeadRemote");
	inline const TCHAR* BranchPoint = TEXT("BranchPoint");
	inline const TCHAR* CreatedById = TEXT("CreatedById");
	inline const TCHAR* CreatedBy = TEXT("CreatedBy");
	inline const TCHAR* CreatedAt = TEXT("CreatedAt");
	inline const TCHAR* DeletedLocal = TEXT("DeletedLocal");
	inline const TCHAR* DeletedRemote = TEXT("DeletedRemote");
}

struct FLoreBranchExplorerUserData
{
	FString Id;
	FString DisplayName;
};

static bool operator==(const FLoreBranchExplorerUserData& Lhs, const FLoreBranchExplorerUserData& Rhs)
{
	return Lhs.Id == Rhs.Id;
}

static bool operator!=(const FLoreBranchExplorerUserData& Lhs, const FLoreBranchExplorerUserData& Rhs)
{
	return Lhs.Id != Rhs.Id;
}

struct FLoreBranchExplorerBranchData
{
	FString Id;
	FString Name;
	FString Category;
	FString ParentId;
	FString HeadLocal;
	FString HeadRemote;
	FString BranchPoint;
	FLoreBranchExplorerUserData CreatedBy;
	FDateTime CreatedAt;
	bool bDeletedLocal  = false;
	bool bDeletedRemote = false;
	TArray<FString> Stack;

	bool HasParent() const
	{
		return !ParentId.IsEmpty();
	}

	bool HasParent(const FString& InParentId) const
	{
		return ParentId == InParentId;
	}

	bool HasParentRecursive(const FString& InParentId) const
	{
		return Stack.Contains(InParentId);
	}

	bool IsPersonal() const
	{
		// Constant defined in LoreSourceControlAPI.h
		return Category == TEXT("personal");
	}

	bool WasCreatedBy(const FString& UserId) const
	{
		// Was the branch created by the given user?
		return CreatedBy.Id == UserId;
	}
};

/** Content shown in the graph area of the consolidated view */
enum class ELoreBranchExplorerView : uint8
{
	RevisionHistory,
	BranchGraph,
};

/** Declared in display order */
enum class ELoreBranchExplorerFileState : uint8
{
	Modified,
	Removed,
	Added,
};

/** A file changed by a revision */
struct FLoreBranchExplorerRevisionFileData
{
	/** The asset name, or the file name when the file holds no asset */
	FString Name;
	/** Display name of the asset type */
	FString AssetType;
	FString RelativeFilePath;
	ELoreBranchExplorerFileState State = ELoreBranchExplorerFileState::Modified;
};

struct FLoreBranchExplorerRevisionData
{
	FString Id;
	FString BranchId;
	FString Message;
	FString ParentIdSelf;
	FString ParentIdMerge;
	FLoreBranchExplorerUserData CreatedBy;
	FDateTime    CreatedAt;
	int64 Number = 0;
	bool bIsSkipped = false;
	/** The files changed by the revision, unset until fetched */
	TOptional<TArray<TSharedPtr<FLoreBranchExplorerRevisionFileData>>> Files;
};

struct FLoreBranchExplorerFilter
{
	bool bShowAllPersonalBranches = false;
	TArray<FLoreBranchExplorerUserData> ShownPersonalBranchOwners;
};

DECLARE_MULTICAST_DELEGATE(FLoreSourceControlAvailable)
DECLARE_MULTICAST_DELEGATE(FLoreSourceControlUnavailable)
DECLARE_MULTICAST_DELEGATE(FLoreSourceControlModuleChanged)
DECLARE_MULTICAST_DELEGATE_OneParam(FLoreSourceControlBranchListChanged, const FString& /*InRepositoryRoot*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlBranchHighlighted, const FString& /*InRepositoryRoot*/, const FString& /*InBranchId*/)
DECLARE_MULTICAST_DELEGATE_ThreeParams(FLoreSourceControlBranchSwitched, const FString& /*InRepositoryRoot*/, const FString& /*InBranchId*/, const FString& /*InRevisionId*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlBranchSynced, const FString& /*InRepositoryRoot*/, const FString& /*InRevisionId*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlBranchCreated, const FString& /*InRepositoryRoot*/, const FString& /*InBranchId*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlBranchDeleted, const FString& /*InRepositoryRoot*/, const FString& /*InBranchId*/)
DECLARE_MULTICAST_DELEGATE_ThreeParams(FLoreSourceControlBranchCommitted, const FString& /*InRepositoryRoot*/, const FString& /*InBranchId*/, const FString& /*InRevisionId*/)
DECLARE_MULTICAST_DELEGATE_FourParams(FLoreSourceControlBranchPushed, const FString& /*InRepositoryRoot*/, const FString& /*InBranchId*/, const FString& /*InRevisionId*/, const FString& /*InUserId*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlCultureChanged, const FString& /*InLanguage*/, const FString& /*InLocale*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlRewoundStateChanged, const FString& /*InRepositoryRoot*/, bool /*bInIsRewound*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlBranchExplorerHistoryChanged, const FString& /*InBranchId*/, const TArray<TSharedPtr<FLoreBranchExplorerRevisionData>>& /*InRevisions*/)
DECLARE_MULTICAST_DELEGATE_TwoParams(FLoreSourceControlBranchExplorerRevisionSelected, const FString& /*InBranchId*/, const FString& /*InRevisionId*/)
DECLARE_MULTICAST_DELEGATE_OneParam(FLoreSourceControlBranchExplorerRevisionDetailsChanged, const FString& /*InRevisionId*/)
DECLARE_MULTICAST_DELEGATE_OneParam(FLoreBranchExplorerViewSwitched, ELoreBranchExplorerView /*InView*/)
DECLARE_MULTICAST_DELEGATE_ThreeParams(FLoreBranchExplorerViewRevisionChanged, ELoreBranchExplorerView /*InView*/, const FString& /*InBranchId*/, const FString& /*InRevisionId*/)

DECLARE_DELEGATE_ThreeParams(FOnEvent, const FString& /*InCorrelationId*/, const FString& /*InEventType*/, const FString& /*InEventData*/);
DECLARE_DELEGATE_TwoParams(FOnCanCreateBranch, bool /*bInCanCreateBranch*/, const FText& /*InErrorMessage*/);

class ILoreSourceControlBranchExplorerController : public TSharedFromThis<ILoreSourceControlBranchExplorerController>
{
public:
	virtual ~ILoreSourceControlBranchExplorerController() {};

	/** Gets whether Lore is connected to a repository or not */
	virtual bool IsAvailableLore() const = 0;

	/** Gets whether the consolidated branch explorer view is enabled, otherwise everything behaves as before it */
	virtual bool IsConsolidatedView() const = 0;

	/** Gets whether the given repository is in a 'rewound' state */
	virtual bool IsRepositoryRewound(const FString& InRepositoryRoot) const = 0;

	/** Gets whether the given repository holds changes that have not been checked in */
	virtual bool IsRepositoryModified(const FString& InRepositoryRoot) const = 0;

	virtual void TickSourceControl() const = 0;

	virtual void Refresh() = 0;

	virtual FString GetUserId() const = 0;
	
	virtual TArray<FString> GetRepositoryRoots() const = 0;

	virtual TArray<TSharedPtr<FLoreBranchExplorerBranchData>> GetBranches() const = 0;

	virtual TArray<FString> GetVisibleArchivedBranchIds() const = 0;
	/** The branch the consolidated view shows: the highlighted one until a switch, the local one otherwise; listed even once archived */
	virtual FString GetSelectedBranchId() const = 0;

	virtual TSharedPtr<FLoreBranchExplorerBranchData> GetBranchData(const FString& BranchId) const = 0;

	/** The repository root of the main repository. */
	virtual FString GetLocalRepositoryRoot() const = 0;
	/** The repository root of the repository being inspected. */
	virtual FString GetRepositoryRoot() const = 0;

	virtual FString GetLocalBranchId(const FString& InRepositoryRoot) const = 0;
	virtual FString GetBranchId(const FString& InRepositoryRoot) const = 0;

	virtual FString GetRevisionId(const FString& InRepositoryRoot) const = 0;
	/** The revision synced on the local branch, personal branches excluded */
	virtual FString GetCurrentLocalRevisionId(const FString& InRepositoryRoot) const = 0;
	/** The number of the given revision; 0 when unknown */
	virtual uint64 GetRevisionNumber(const FString& InRevisionId) const = 0;

	virtual bool IsRewound() const = 0;

	virtual int32 GetNumConflictsRemaining() const = 0;

	/** Whether the inspected repository can be synced to the given revision right now */
	virtual bool CanSyncToRevision(const FString& InRevisionId, FText* OutErrorMessage = nullptr) const = 0;
	virtual void SyncToRevision(const FString& InRevisionId) = 0;
	/** Promotes the given revision, which the inspected repository must be rewound to, as the latest */
	virtual void RestoreAsLatest(const FString& InRevisionId) = 0;

	virtual void HighlightBranch(const TSharedRef<FLoreBranchExplorerBranchData> InHighlightedBranch) = 0;

	virtual bool SwitchRepository(const FString& InRepositoryRoot) = 0;
	virtual bool CanSwitchRepository(const FString& InRepositoryRoot) const = 0;

	virtual bool SwitchBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) = 0;
	virtual bool CanSwitchBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage = nullptr) const = 0;

	virtual void Invoke(const FString& InCorrelationId, const FString& InMethod, const FString& InArgs, const FOnEvent& InCallback) = 0;

	virtual void DockTabInLayout() = 0;

	virtual bool CanCreateBranch(const FString& InRepositoryRoot, FText* OutErrorMessage = nullptr) const = 0;
	virtual void CanCreateBranchWithNameAsync(const FString& InRepositoryRoot, const FString& InBranchName, const FOnCanCreateBranch& InCallback) const = 0;
	virtual bool CreateBranch(const FString& InRepositoryRoot, const FString& InBranchName, const FString& InParentBranchId) = 0;

	virtual bool CanMergeBranch(const TSharedPtr<FLoreBranchExplorerBranchData> InMergingBranch, FText* OutErrorMessage = nullptr) const = 0;
	virtual bool CanMergeFromBranch(const TSharedPtr<FLoreBranchExplorerBranchData> InMergingBranch, FText* OutErrorMessage = nullptr) const = 0;
	virtual bool MergeBranch(const TSharedRef<FLoreBranchExplorerBranchData> InMergingBranch, bool bArchiveSourceAfterMerge = false) = 0;

	virtual bool CanArchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage = nullptr) const = 0;
	virtual void ArchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) = 0;

	virtual bool CanUnarchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage = nullptr) const = 0;
	virtual void UnarchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) = 0;

	virtual FText GetBranchDisplayName(const FString& InRepositoryRoot, const FString& InBranchId) const = 0;

	virtual void SetPersistentExpandedBranchIds(const TArray<FString>& InExpandedBranchIds) = 0;
	virtual bool GetPersistentExpandedBranchIds(TArray<FString>& OutExpandedBranchIds) const = 0;

	virtual TSharedRef<FLoreBranchExplorerFilter> GetViewFilter() = 0;

	virtual TArray<FLoreBranchExplorerUserData> GetPersonalBranchOwners() = 0;

	/** Broadcasts the given branch's cached history, fetching the first page again when none is cached or the branch heads moved */
	virtual void RequestBranchHistory(const FString& InBranchId) = 0;
	/** Appends the next page to the loaded branch history, returns false when there is nothing to request */
	virtual bool RequestNextBranchHistoryPage() = 0;
	/** The branch whose history is loaded or being loaded */
	virtual FString GetBranchHistoryBranchId() const = 0;
	/** Gets whether the first page of the branch history is being loaded */
	virtual bool IsBranchHistoryLoading() const = 0;

	/** Switches the content of the consolidated view's graph area, broadcasting when it changes */
	virtual void SwitchView(ELoreBranchExplorerView InView) = 0;
	virtual ELoreBranchExplorerView GetCurrentView() const = 0;
	/** Switches to the given view, which brings the given revision into sight; Revision Details show it meanwhile */
	virtual void ShowRevisionInView(ELoreBranchExplorerView InView, const FString& InBranchId, const FString& InRevisionId) = 0;

	/** Sets the revision whose details are shown, shared by every view of the branch explorer, and the branch it is shown from; empty for none */
	virtual void SelectRevision(const FString& InBranchId, const FString& InRevisionId) = 0;
	virtual FString GetSelectedRevisionBranchId() const = 0;
	virtual FString GetSelectedRevisionId() const = 0;

	/** Broadcasts the details of the given revision of the inspected repository, fetching what the given branch has not cached */
	virtual void RequestRevisionDetails(const FString& InBranchId, const FString& InRevisionId) = 0;
	/** The given revision as cached for the given branch, null when not fetched */
	virtual TSharedPtr<FLoreBranchExplorerRevisionData> FindRevision(const FString& InBranchId, const FString& InRevisionId) const = 0;
	virtual bool IsRevisionLoading(const FString& InRevisionId) const = 0;
	virtual bool IsRevisionFilesLoading(const FString& InRevisionId) const = 0;

public:
	virtual FLoreSourceControlAvailable& OnProviderAvailable() = 0;
	virtual FLoreSourceControlUnavailable& OnProviderUnavailable() = 0;
	virtual FLoreSourceControlModuleChanged& OnModuleChanged() = 0;
	virtual FLoreSourceControlBranchListChanged& OnBranchListChanged() = 0;
	virtual FLoreSourceControlBranchHighlighted& OnBranchHighlighted() = 0;
	virtual FLoreSourceControlBranchSwitched& OnBranchSwitched() = 0;
	virtual FLoreSourceControlBranchSynced& OnBranchSynced() = 0;
	virtual FLoreSourceControlBranchCreated& OnBranchCreated() = 0;
	virtual FLoreSourceControlBranchDeleted& OnBranchDeleted() = 0;
	virtual FLoreSourceControlBranchCommitted& OnBranchCommitted() = 0;
	virtual FLoreSourceControlBranchPushed& OnBranchPushed() = 0;
	virtual FLoreSourceControlCultureChanged& OnCultureChanged() = 0;
	virtual FLoreSourceControlRewoundStateChanged& OnRewoundStateChanged() = 0;
	virtual FLoreSourceControlBranchExplorerHistoryChanged& OnBranchHistoryChanged() = 0;
	virtual FLoreSourceControlBranchExplorerRevisionSelected& OnRevisionSelected() = 0;
	virtual FLoreSourceControlBranchExplorerRevisionDetailsChanged& OnRevisionDetailsChanged() = 0;
	virtual FLoreBranchExplorerViewSwitched& OnViewSwitched() = 0;
	virtual FLoreBranchExplorerViewRevisionChanged& OnViewRevisionChanged() = 0;
};
