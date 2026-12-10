// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "ISourceControlChangelist.h"
#include "LoreSourceControlBranchExplorerCache.h"
#include "LoreSourceControlSchema.h"

/** Loads the branch histories shown by the branch explorer into the cache of the explorer */
class FLoreSourceControlBranchExplorerHistoryController : public TSharedFromThis<FLoreSourceControlBranchExplorerHistoryController>
{
public:
	/** Reads the branch list and the synced branch from the owning explorer controller, which must outlive it along with its cache */
	FLoreSourceControlBranchExplorerHistoryController(const ILoreSourceControlBranchExplorerController& InOwner, FLoreSourceControlBranchExplorerCache& InCache);

	/** Broadcasts the given branch's cached history, fetching the first page again when none is cached or the branch heads moved */
	void RequestHistory(const FString& InBranchId);
	/** Appends the next page to the loaded history, returns false when there is nothing to request */
	bool RequestNextPage();
	/** The branch whose history is loaded or being loaded */
	const FString& GetBranchId() const;
	/** Gets whether the first page of the history is being loaded */
	bool IsLoading() const;
	/** Forgets the shown history when its branch was deleted, reloads it when it is empty or its heads moved */
	void OnBranchListRefreshed(const TSet<FString>& InDeletedBranchIds);
	/** Forgets the shown history, the cache keeps what was loaded */
	void Reset();

	FLoreSourceControlBranchExplorerHistoryChanged& OnHistoryChanged();

private:
	void FetchHistory(const FString& InRepositoryRoot, const FString& InBranchId, bool bInNextPage);
	/** The history carries on into the parent branches, only the branch point is kept from them */
	bool IsHistoryRevision(const FString& InBranchId, const FLoreSourceControlSnapshot& InSnapshot) const;
	bool HasReachedInitialRevision(const FString& InBranchId, const FLoreBranchExplorerBranchContext& InContext) const;
	void AppendPage(const FString& InRepositoryRoot, const FString& InBranchId, FLoreBranchExplorerBranchContext& InOutContext, const TArray<FSourceControlChangelistRef>& InChangelists);
	/** Lists the revisions above the listed head, returns false when the page does not reach it */
	bool PrependRevisions(const FString& InRepositoryRoot, const FString& InBranchId, FLoreBranchExplorerBranchContext& InOutContext, const TArray<FSourceControlChangelistRef>& InChangelists);
	/** Adds the revision to the context, sharing the entry another context of the repository holds, and records the revision number a restore brought back */
	TSharedPtr<FLoreBranchExplorerRevisionData> AddHistoryRevision(const FString& InRepositoryRoot, FLoreBranchExplorerBranchContext& InOutContext, const FLoreSourceControlSnapshot& InSnapshot) const;
	/** Compares the heads the first page was fetched from with the current ones */
	bool HaveHeadsMoved(const FString& InBranchId, const FLoreBranchExplorerBranchContext& InContext) const;
	FString GetBranchPoint(const FString& InBranchId) const;

	static constexpr int32 PageSize = 50;

	const ILoreSourceControlBranchExplorerController& Owner;
	FLoreSourceControlBranchExplorerCache& Cache;
	FString HistoryBranchId;
	uint32 LastRequestId = 0;
	FLoreSourceControlBranchExplorerHistoryChanged OnHistoryChangedDelegate;
};
