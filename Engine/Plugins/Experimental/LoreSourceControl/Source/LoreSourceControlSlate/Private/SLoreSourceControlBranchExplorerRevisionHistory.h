// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Layout/Visibility.h"
#include "Styling/SlateTypes.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class ILoreSourceControlBranchExplorerController;
struct FLoreBranchExplorerRevisionData;

/** Read-only history of the branch selected in the branch explorer */
class SLoreSourceControlBranchExplorerRevisionHistory : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlBranchExplorerRevisionHistory) {}
		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlBranchExplorerController>, Controller)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SLoreSourceControlBranchExplorerRevisionHistory() override;

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Selects the given revision once the given branch is shown, loading its history page by page until it is listed */
	void ShowRevision(const FString& InBranchId, const FString& InRevisionId);

private:
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FLoreBranchExplorerRevisionData> InItem, const TSharedRef<STableViewBase>& InOwnerTable);
	void OnListViewScrolled(double InScrollOffset);
	void OnSelectionChanged(TSharedPtr<FLoreBranchExplorerRevisionData> InItem, ESelectInfo::Type InSelectInfo);

	/** Gets the revision synced on the shown branch, returns false when the user is not on it */
	bool GetSyncedRevision(FString& OutRevisionId, uint64& OutRevisionNumber) const;
	/** Highlights the synced revision when listed, the latest one otherwise */
	void SelectDefaultRevision();
	/** Selects the pending revision once listed, or no row when the history ends without it */
	void ResolvePendingRevision();
	bool HasPendingRevision() const;

	void OnBranchSwitched(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId);
	void OnBranchSynced(const FString& InRepositoryRoot, const FString& InRevisionId);
	void OnRewoundStateChanged(const FString& InRepositoryRoot, bool bInIsRewound);
	void OnBranchHistoryChanged(const FString& InBranchId, const TArray<TSharedPtr<FLoreBranchExplorerRevisionData>>& InRevisions);

	/** The branch shown, owned by the controller; its history is requested once the view is ticked */
	FString GetBranchId() const;

	TSharedRef<SWidget> MakeArchivedBranchBanner();
	FText GetArchivedBranchMessage() const;
	/** The shown branch stays listed while archived, read-only and dimmed */
	bool IsBranchArchived() const;
	bool CanUnarchiveBranch() const;
	void UnarchiveBranch();

	EVisibility GetThrobberVisibility() const;
	EVisibility GetListVisibility() const;

	TSharedPtr<ILoreSourceControlBranchExplorerController> Controller;

	/** Revisions listed, must be kept alive for SListView */
	TArray<TSharedPtr<FLoreBranchExplorerRevisionData>> Items;

	TSharedPtr<SListView<TSharedPtr<FLoreBranchExplorerRevisionData>>> ListView;

	FTableColumnHeaderStyle HeaderColumnStyle;
	FHeaderRowStyle HeaderRowStyle;

	/** Whether the repository has conflicts or changes pending check-in, as of the last tick */
	bool bHasConflicts = false;
	bool bHasChangesToCheckIn = false;

	/** Set once the user picks a row, which then stays selected instead of the default one */
	bool bHasUserSelection = false;
	/** The branch the selection belongs to, a newly shown branch starts from the default row */
	FString SelectionBranchId;

	/** The revision to select once listed, empty for none; it takes the place of the default one meanwhile */
	FString PendingRevisionId;
	/** The branch whose history lists the pending revision, which is dropped if another branch is shown */
	FString PendingRevisionBranchId;
	/** Set when the history ends without the pending revision, no row is highlighted then until the user picks one */
	bool bIsPendingRevisionUnlisted = false;

	bool bPageRequestInFlight = false;
	/** Set when the controller declines a page request, cleared on each data change */
	bool bReachedLastRevision = false;
};
