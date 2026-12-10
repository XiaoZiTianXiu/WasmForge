// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchExplorerHistoryController.h"
#include "LoreSourceControlBranchExplorerUtils.h"
#include "LoreSourceControlChangelist.h"
#include "LoreSourceControlModule.h"
#include "SourceControlOperations.h"

DEFINE_LOG_CATEGORY_STATIC(LogLoreBranchExplorerHistory, Log, All);

namespace Helpers
{

/** Skipped revisions are worked out per page, so a restore listed on an earlier page would not mark the later ones */
static void MarkSkippedRevisions(const TArray<TSharedPtr<FLoreBranchExplorerRevisionData>>& InRevisions, const TMap<FString, int64>& InRestoredNumbers)
{
	// Marks are only added, as a restore never unskips
	int64 RestoredNumber = 0;
	for (const TSharedPtr<FLoreBranchExplorerRevisionData>& Revision : InRevisions)
	{
		if (RestoredNumber > 0)
		{
			if (Revision->Number == RestoredNumber)
			{
				RestoredNumber = 0;
			}
			else
			{
				Revision->bIsSkipped = true;
			}
		}

		if (RestoredNumber == 0)
		{
			RestoredNumber = InRestoredNumbers.FindRef(Revision->Id);
		}
	}
}

static const FLoreSourceControlSnapshot& GetSnapshot(const FSourceControlChangelistRef& InChangelist)
{
	return StaticCastSharedRef<FLoreSourceControlChangelist>(InChangelist)->GetSnapshot();
}

} // namespace Helpers

FLoreSourceControlBranchExplorerHistoryController::FLoreSourceControlBranchExplorerHistoryController(const ILoreSourceControlBranchExplorerController& InOwner, FLoreSourceControlBranchExplorerCache& InCache)
	: Owner(InOwner)
	, Cache(InCache)
{
}

void FLoreSourceControlBranchExplorerHistoryController::RequestHistory(const FString& InBranchId)
{
	if (InBranchId.IsEmpty())
	{
		return;
	}

	HistoryBranchId = InBranchId;

	const FString RepositoryRoot = Owner.GetRepositoryRoot();
	if (RepositoryRoot.IsEmpty())
	{
		OnHistoryChangedDelegate.Broadcast(InBranchId, TArray<TSharedPtr<FLoreBranchExplorerRevisionData>>());
		return;
	}

	FLoreBranchExplorerBranchContext& Context = Cache.FindOrAddContext(RepositoryRoot, InBranchId);
	Context.bNextPageFailed = false;

	// A first page still loading was fetched from the old heads, so it is fetched again
	const bool bIsFirstPageLoading = Context.bRequestInFlight && Context.History.IsEmpty();
	if (HaveHeadsMoved(InBranchId, Context) || (Context.History.IsEmpty() && !bIsFirstPageLoading))
	{
		FetchHistory(RepositoryRoot, InBranchId, /*bInNextPage*/false);
	}

	OnHistoryChangedDelegate.Broadcast(InBranchId, Context.History);
}

bool FLoreSourceControlBranchExplorerHistoryController::RequestNextPage()
{
	const FString RepositoryRoot = Owner.GetRepositoryRoot();
	FLoreBranchExplorerBranchContext* Context = Cache.FindContext(RepositoryRoot, HistoryBranchId);
	if (Context == nullptr || Context->bRequestInFlight || Context->bLastRevisionLoaded || Context->bNextPageFailed || Context->History.IsEmpty())
	{
		return false;
	}

	FetchHistory(RepositoryRoot, HistoryBranchId, /*bInNextPage*/true);
	return Context->bRequestInFlight;
}

const FString& FLoreSourceControlBranchExplorerHistoryController::GetBranchId() const
{
	return HistoryBranchId;
}

bool FLoreSourceControlBranchExplorerHistoryController::IsLoading() const
{
	const FLoreBranchExplorerBranchContext* Context = Cache.FindContext(Owner.GetRepositoryRoot(), HistoryBranchId);
	return Context != nullptr && Context->bRequestInFlight && Context->History.IsEmpty();
}

void FLoreSourceControlBranchExplorerHistoryController::OnBranchListRefreshed(const TSet<FString>& InDeletedBranchIds)
{
	// Cleared so a later request for it starts over
	if (InDeletedBranchIds.Contains(HistoryBranchId))
	{
		HistoryBranchId.Empty();
	}

	// The shown history gets the new revisions now, the other cached ones once requested again; an empty one may have failed to load
	const FLoreBranchExplorerBranchContext* Context = Cache.FindContext(Owner.GetRepositoryRoot(), HistoryBranchId);
	if (Context != nullptr && (Context->History.IsEmpty() || Context->bNextPageFailed || HaveHeadsMoved(HistoryBranchId, *Context)))
	{
		RequestHistory(HistoryBranchId);
	}
}

void FLoreSourceControlBranchExplorerHistoryController::Reset()
{
	HistoryBranchId.Empty();
}

FLoreSourceControlBranchExplorerHistoryChanged& FLoreSourceControlBranchExplorerHistoryController::OnHistoryChanged()
{
	return OnHistoryChangedDelegate;
}

void FLoreSourceControlBranchExplorerHistoryController::FetchHistory(const FString& InRepositoryRoot, const FString& InBranchId, bool bInNextPage)
{
	FLoreBranchExplorerBranchContext& Context = Cache.FindOrAddContext(InRepositoryRoot, InBranchId);

	// Also discards the response of a request still in flight
	const uint32 RequestId = ++LastRequestId;
	Context.RequestId = RequestId;
	Context.bRequestInFlight = false;

	const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Owner.GetBranchData(InBranchId);

	TSharedRef<FGetSubmittedChangelists> Operation = ISourceControlOperation::Create<FGetSubmittedChangelists>();
	Operation->SetBranch(InBranchId);
	Operation->SetPaginationLimit(PageSize);
	if (bInNextPage)
	{
		Operation->SetPaginationRevisionOffset(Context.History.Last()->Id);
	}
	else if (BranchData.IsValid())
	{
		Context.HeadLocal = BranchData->HeadLocal;
		Context.HeadRemote = BranchData->HeadRemote;
	}

	Context.bRequestInFlight = true;

	FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSPLambda(this,
			[this, InRepositoryRoot, InBranchId, RequestId, bInNextPage](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
			{
				FLoreBranchExplorerBranchContext* Context = Cache.FindContext(InRepositoryRoot, InBranchId);
				if (Context == nullptr || Context->RequestId != RequestId)
				{
					return;
				}

				Context->bRequestInFlight = false;

				// Listing reads the branch points of the shown repository, so the page is fetched again once its repository is shown
				if (InRepositoryRoot != Owner.GetRepositoryRoot())
				{
					if (!bInNextPage)
					{
						Context->HeadLocal.Empty();
						Context->HeadRemote.Empty();
					}
					return;
				}

				const TArray<FSourceControlChangelistRef>& Changelists = StaticCastSharedRef<FGetSubmittedChangelists>(InOperation)->GetSubmittedChangelists();
				if (InResult != ECommandResult::Succeeded)
				{
					UE_LOGF(LogLoreBranchExplorerHistory, Warning, "Failed to fetch the history of branch %ls.", *InBranchId);
					// Stops the view from requesting the same page again, a failed page is retried on the next refresh
					if (bInNextPage)
					{
						Context->bNextPageFailed = true;
					}
					else
					{
						Context->HeadLocal.Empty();
						Context->HeadRemote.Empty();
					}
				}
				else if (bInNextPage)
				{
					AppendPage(InRepositoryRoot, InBranchId, *Context, Changelists);
				}
				else if (!PrependRevisions(InRepositoryRoot, InBranchId, *Context, Changelists))
				{
					Context->History.Empty();
					Context->RestoredNumbers.Empty();
					AppendPage(InRepositoryRoot, InBranchId, *Context, Changelists);
				}

				Helpers::MarkSkippedRevisions(Context->History, Context->RestoredNumbers);
				OnHistoryChangedDelegate.Broadcast(InBranchId, Context->History);
			}
		)
	);
}

bool FLoreSourceControlBranchExplorerHistoryController::IsHistoryRevision(const FString& InBranchId, const FLoreSourceControlSnapshot& InSnapshot) const
{
	return InSnapshot.BranchId == InBranchId || InSnapshot.Id == GetBranchPoint(InBranchId);
}

bool FLoreSourceControlBranchExplorerHistoryController::HasReachedInitialRevision(const FString& InBranchId, const FLoreBranchExplorerBranchContext& InContext) const
{
	return !InContext.History.IsEmpty()
		&& (InContext.History.Last()->Id == GetBranchPoint(InBranchId) || InContext.History.Last()->Number == 1);
}

void FLoreSourceControlBranchExplorerHistoryController::AppendPage(const FString& InRepositoryRoot, const FString& InBranchId, FLoreBranchExplorerBranchContext& InOutContext, const TArray<FSourceControlChangelistRef>& InChangelists)
{
	// A page starts at the offset revision, which is already listed, but cached results start at the head instead
	int32 FirstNewIndex = 0;
	if (!InOutContext.History.IsEmpty())
	{
		const FString& ListedLastId = InOutContext.History.Last()->Id;
		const int32 ListedLastIndex = InChangelists.IndexOfByPredicate([&ListedLastId](const FSourceControlChangelistRef& InItem)
		{
			return Helpers::GetSnapshot(InItem).Id == ListedLastId;
		});
		if (ListedLastIndex == INDEX_NONE)
		{
			UE_LOGF(LogLoreBranchExplorerHistory, Warning, "A history page of branch %ls does not continue the listed revisions, paging stopped.", *InBranchId);
			InOutContext.bLastRevisionLoaded = true;
			return;
		}
		FirstNewIndex = ListedLastIndex + 1;
	}

	const int32 NumListedBefore = InOutContext.History.Num();
	for (const FSourceControlChangelistRef& Item : MakeArrayView(InChangelists).RightChop(FirstNewIndex))
	{
		const FLoreSourceControlSnapshot& Snapshot = Helpers::GetSnapshot(Item);
		if (IsHistoryRevision(InBranchId, Snapshot))
		{
			InOutContext.History.Add(AddHistoryRevision(InRepositoryRoot, InOutContext, Snapshot));
		}
	}

	// The next page starts at the last listed revision, so a page adding none would be fetched again
	const bool bAddedNone = InOutContext.History.Num() == NumListedBefore;
	const bool bShortPage = InChangelists.Num() < PageSize;
	InOutContext.bLastRevisionLoaded = bShortPage || bAddedNone || HasReachedInitialRevision(InBranchId, InOutContext);
}

bool FLoreSourceControlBranchExplorerHistoryController::PrependRevisions(const FString& InRepositoryRoot, const FString& InBranchId, FLoreBranchExplorerBranchContext& InOutContext, const TArray<FSourceControlChangelistRef>& InChangelists)
{
	if (InOutContext.History.IsEmpty())
	{
		return false;
	}

	const FString ListedHeadId = InOutContext.History[0]->Id;
	TArray<TSharedPtr<FLoreBranchExplorerRevisionData>> NewRevisions;
	for (const FSourceControlChangelistRef& Item : InChangelists)
	{
		const FLoreSourceControlSnapshot& Snapshot = Helpers::GetSnapshot(Item);
		if (Snapshot.Id == ListedHeadId)
		{
			InOutContext.History.Insert(MoveTemp(NewRevisions), 0);
			return true;
		}
		if (IsHistoryRevision(InBranchId, Snapshot))
		{
			NewRevisions.Add(AddHistoryRevision(InRepositoryRoot, InOutContext, Snapshot));
		}
	}
	return false;
}

TSharedPtr<FLoreBranchExplorerRevisionData> FLoreSourceControlBranchExplorerHistoryController::AddHistoryRevision(const FString& InRepositoryRoot, FLoreBranchExplorerBranchContext& InOutContext, const FLoreSourceControlSnapshot& InSnapshot) const
{
	if (InSnapshot.PromotedFromSequence > 0)
	{
		InOutContext.RestoredNumbers.Add(InSnapshot.Id, InSnapshot.PromotedFromSequence);
	}

	// Kept so what was fetched of it stays, a revision only changes by being skipped
	TSharedPtr<FLoreBranchExplorerRevisionData> Revision = Cache.FindRevision(InRepositoryRoot, InSnapshot.Id);
	if (Revision.IsValid())
	{
		Revision->bIsSkipped |= InSnapshot.bIsSkipped;
	}
	else
	{
		Revision = LoreSourceControlBranchExplorerUtils::MakeRevisionData(InSnapshot);
	}

	InOutContext.Revisions.Add(InSnapshot.Id, Revision);
	return Revision;
}

bool FLoreSourceControlBranchExplorerHistoryController::HaveHeadsMoved(const FString& InBranchId, const FLoreBranchExplorerBranchContext& InContext) const
{
	const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Owner.GetBranchData(InBranchId);
	return BranchData.IsValid() && (InContext.HeadLocal != BranchData->HeadLocal || InContext.HeadRemote != BranchData->HeadRemote);
}

FString FLoreSourceControlBranchExplorerHistoryController::GetBranchPoint(const FString& InBranchId) const
{
	const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Owner.GetBranchData(InBranchId);
	return BranchData.IsValid() ? BranchData->BranchPoint : FString();
}
