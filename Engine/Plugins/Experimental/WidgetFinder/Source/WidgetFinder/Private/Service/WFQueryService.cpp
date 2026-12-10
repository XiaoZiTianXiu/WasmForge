// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Service/WFQueryService.h"
#include "Algo/BinarySearch.h"
#include "Cache/WFCache.h"
#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "Highlight/WFHighlighter.h"
#include "IWFCoreStore.h"
#include "Internationalization/Internationalization.h"
#include "Math/UnrealMathUtility.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Query/WFGraph.h"
#include "Service/WFObserverRegistry.h"
#include "WFCoreBackendRegistry.h"
#include "WFLog.h"
#include "WHRefCache.h"
#include "Widgets/SWidget.h"

namespace UE::WidgetFinder::Private
{
	FQueryExec FQueryExec::FromRequest(const FWidgetFinderQueryRequest& Request)
	{
		FQueryExec Exec;
		if (Request.Limit >= 0)
		{
			Exec.Limit = Request.Limit;
		}
		if (Request.Offset > 0)
		{
			Exec.Offset = Request.Offset;
		}
		return Exec;
	}

	namespace Service
	{
		/** Both sides scale with the row count: past the fraction, one full read is cheaper than that many per-id queries. */
		static TAutoConsoleVariable<float> CVarSnapshotPatchMaxFraction(
			TEXT("WidgetFinder.Query.SnapshotPatchMaxFraction"),
			0.5f,
			TEXT("Fraction of the row snapshot one store update may change before the snapshot is re-read from the store instead of patched per id."),
			ECVF_Default);

		static float GetSnapshotPatchMaxFraction()
		{
			return FMath::Clamp(CVarSnapshotPatchMaxFraction.GetValueOnGameThread(), 0.0f, 1.0f);
		}
	}

	// For the service's whole life, not per Start: an observer handler may stop the service from inside the
	// registry's own loops, which then carry on over an emptied map rather than a freed registry.
	FQueryService::FQueryService()
		: Observers(MakeUnique<FObserverRegistry>(*this))
	{
	}

	FQueryService::~FQueryService()
	{
		// Shares Stop's teardown so the two cannot drift, minus its broadcast: listeners must not be handed a
		// service already going away. One never started has nothing to tear down.
		Teardown();
	}

	void FQueryService::Start()
	{
		if (bStarted)
		{
			return;
		}
		bStarted = true;

		FBackendRegistry& BackendRegistry = FBackendRegistry::Get();
		BackendRegistry.OnBackendsChanged().AddRaw(this, &FQueryService::HandleBackendsChanged);

		WidgetGraph = MakeUnique<FGraph>();

		Highlighter = MakeUnique<FHighlighter>();
		Highlighter->Enable();

		// Here rather than in the cache: a reaction to a flush may stop the service and destroy the cache, which
		// is safe from this frame, and the ticker tolerates being removed from inside its own call. One per-frame
		// ticker that the cache throttles, since a ticker's delay is fixed at registration.
		FlushTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FQueryService::Tick), 0.0f);

		// The highest-priority backend that opens. SwitchBackend can change it live.
		StartBestAvailableBackend();

		// The primed backlog drains at the flush budget over the next frames, the first query finishing it.
		// Symmetric with Stop: listeners learn the backend changed before the first flush reports rows.
		StoreUpdatedEvent.Broadcast(/*bStructuralChange*/ true);
	}

	void FQueryService::Stop()
	{
		if (!bStarted)
		{
			return;
		}

		Teardown();

		// Once the state is consistent, so consumers re-materialize from the now-empty store.
		StoreUpdatedEvent.Broadcast(/*bStructuralChange*/ true);
	}

	void FQueryService::Teardown()
	{
		if (!bStarted)
		{
			return;
		}
		bStarted = false;

		// Dependency order, the reverse of Start, so no subscription outlives what it points at.
		FBackendRegistry::Get().OnBackendsChanged().RemoveAll(this);
		FTSTicker::GetCoreTicker().RemoveTicker(FlushTickerHandle);
		FlushTickerHandle.Reset();

		// Closing empties the store: SQLite is in-memory and dies with the instance, and TEDS removes its rows
		// from the shared store.
		ShutdownBackend();

		if (Highlighter.IsValid())
		{
			Highlighter->Disable();
		}
		Highlighter.Reset();
		WidgetGraph.Reset();

		// Forget the choice, so a later Start re-picks by priority rather than pinning whatever happened to be
		// selected when the service stopped.
		ActiveBackendId = NAME_None;

		// Last, with the service in a consistent stopped state, from which a cancel handler may start it again.
		// Cancelling rather than dropping matters for the async WaitForQuery tool: only an observer resolving
		// completes its promise, so a silently discarded one would leave the call hanging.
		Observers->CancelAll(NSLOCTEXT("WFQueryService", "ObserverServiceStopped",
			"The Widget Finder service was stopped, so the wait was cancelled."));
	}

	bool FQueryService::CreateAndStartBackend(FName BackendId)
	{
		// Up front, so callers reflect the choice even if the backend fails to open.
		ActiveBackendId = BackendId;

		FBackendRegistry& BackendRegistry = FBackendRegistry::Get();
		Store = BackendRegistry.CreateBackend(BackendId);
		if (!Store.IsValid())
		{
			// Warning, not Error: one candidate failing is a recoverable fallback step, the caller trying the
			// next backend and erroring only if none open.
			UE_LOGF(LogWidgetFinder, Warning, "Storage backend '%ls' is not registered.", *BackendId.ToString());
			return false;
		}
		if (!Store->Open())
		{
			UE_LOGF(LogWidgetFinder, Warning, "Could not open the '%ls' store.", *BackendId.ToString());
			Store.Reset();
			return false;
		}

		// The cache holds a reference to the store, so it waits for an open backend.
		Cache = MakeUnique<FCache>(*Store);
		Cache->Start();

		bGraphDirty = true;
		return true;
	}

	bool FQueryService::StartBestAvailableBackend()
	{
		FBackendRegistry& BackendRegistry = FBackendRegistry::Get();

		// GetBackendIds is priority-ordered, so the first to open becomes active and an unavailable preferred
		// backend, TEDS without its subsystem say, falls back.
		for (const FName BackendId : BackendRegistry.GetBackendIds())
		{
			if (CreateAndStartBackend(BackendId))
			{
				return true;
			}
		}

		// Nothing opened, so no backend is active. Honours GetActiveBackendId's empty-if-none contract, and
		// leaves the picker showing nothing rather than falsely marking the preferred backend as running.
		ActiveBackendId = NAME_None;
		UE_LOGF(LogWidgetFinder, Error, "No storage backend could be opened; the store will be empty.");
		return false;
	}

	void FQueryService::ShutdownBackend()
	{
		if (Cache.IsValid())
		{
			Cache->Stop();
		}
		Cache.Reset();
		Store.Reset();
		if (WidgetGraph.IsValid())
		{
			WidgetGraph->Reset();
		}
		bGraphDirty = true;

		Rows.Reset();
		RowById.Reset();
		bRowsValid = false;
		bRowsHaveMeta = false;
	}

	bool FQueryService::Tick(float /*DeltaTime*/)
	{
		// While a loading screen thread drives Slate, its widgets are painted there, so the scans wait until it ends.
		if (GSlateLoadingThreadId != 0)
		{
			return true;
		}

		FStoreUpdate Update;
		if (Cache.IsValid() && Cache->Flush(Update))
		{
			HandleCacheUpdated(Update);
		}
		return true;
	}

	void FQueryService::SwitchBackend(FName NewBackendId)
	{
		// Only meaningful while running: opening a backend here would leave a store scanning behind a service
		// reporting itself stopped. A stopped one picks by priority on the next Start.
		if (!bStarted)
		{
			return;
		}

		if (NewBackendId == ActiveBackendId && Store.IsValid())
		{
			return;
		}

		ShutdownBackend();

		// A requested backend that fails to open falls back rather than leaving the service storeless under
		// its name, which GetActiveBackendId would misreport and HandleBackendsChanged never repair.
		if (!CreateAndStartBackend(NewBackendId))
		{
			StartBestAvailableBackend();
		}

		// A different store instance now, so let consumers re-materialize from it.
		StoreUpdatedEvent.Broadcast(/*bStructuralChange*/ true);
	}

	void FQueryService::HandleBackendsChanged()
	{
		// Stop unsubscribes, but a backend registering must never resurrect a stopped service.
		if (!bStarted)
		{
			return;
		}

		// An unregistered active backend, its module having unloaded say, falls back to the best that still
		// opens, so queries keep working.
		FBackendRegistry& BackendRegistry = FBackendRegistry::Get();
		if (!BackendRegistry.HasBackend(ActiveBackendId))
		{
			ShutdownBackend();
			StartBestAvailableBackend();
			StoreUpdatedEvent.Broadcast(/*bStructuralChange*/ true);
		}
	}

	void FQueryService::HandleCacheUpdated(const FStoreUpdate& Update)
	{
		// The graph is built purely from parent/child and sibling order, so only a structural change invalidates it,
		// attribute-only churn leaving it valid.
		bGraphDirty |= Update.bStructural;

		// Past the fraction, one full read is cheaper than that many per-id queries.
		if (Update.bReset || Update.ChangedIds.Num() > Rows.Num() * Service::GetSnapshotPatchMaxFraction())
		{
			bRowsValid = false;
		}
		else if (bRowsValid)
		{
			PatchRows(Update);
		}

		StoreUpdatedEvent.Broadcast(Update.bStructural);

		// The observers event-driven wake-up. Timeouts ride a separate ticker in the registry, an idle store never reaching here.
		Observers->EvaluateAll();
	}

	void FQueryService::PatchRows(const FStoreUpdate& Update)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FQueryService::PatchRows);

		// Same ordering as the store's QueryRows, so a patched snapshot equals a fresh read.
		const auto ByPath = [](const FRecordPtr& Row, const FString& Path)
		{
			return Row->Path.Compare(Path, ESearchCase::CaseSensitive) < 0;
		};

		for (const FWidgetId Id : Update.ChangedIds)
		{
			FRecord Fresh;
			const bool bStored = Store->QueryRow(Id, Fresh, bRowsHaveMeta);
			if (const FRecordPtr* Existing = RowById.Find(Id))
			{
				if (bStored)
				{
					// The id is the path's hash, so the row keeps its position: update the shared instance.
					**Existing = MoveTemp(Fresh);
				}
				else
				{
					// At its sorted position, or the slow way should the stored path ever have drifted.
					const int32 Index = Algo::LowerBound(Rows, (*Existing)->Path, ByPath);
					if (Index < Rows.Num() && Rows[Index] == *Existing)
					{
						Rows.RemoveAt(Index);
					}
					else
					{
						Rows.RemoveSingle(*Existing);
					}
					RowById.Remove(Id);
				}
			}
			else if (bStored)
			{
				FRecordPtr Added = MakeShared<FRecord>(MoveTemp(Fresh));
				Rows.Insert(Added, Algo::LowerBound(Rows, Added->Path, ByPath));
				RowById.Add(Id, MoveTemp(Added));
			}
		}
	}

	void FQueryService::RequestReprime()
	{
		if (Cache.IsValid())
		{
			Cache->RequestReprime();
		}
	}

	void FQueryService::EnsureGraphBuilt()
	{
		if (!bGraphDirty || !Store.IsValid() || !WidgetGraph.IsValid())
		{
			return;
		}

		// The whole tree, not just the query's matches, so a widget the query itself excludes still counts
		// toward a relationship match. Shares the snapshot's instances, so meta loaded later reaches it too.
		WidgetGraph->Build(TArray<FRecordPtr>(GetRowsView(/*bLoadMeta*/ false)));
		bGraphDirty = false;
	}

	TConstArrayView<FRecordPtr> FQueryService::GetRowsView(bool bLoadMeta)
	{
		if (!bRowsValid)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FQueryService::ReadRows);

			// Meta only when this query reads it: a scalar query pays for the rows alone.
			Store->QueryRows(Rows, bLoadMeta);

			// New instances, so a graph built over the old ones would evaluate stale, meta-less records.
			bGraphDirty = true;
			RowById.Reset();
			RowById.Reserve(Rows.Num());
			for (const FRecordPtr& Row : Rows)
			{
				RowById.Add(Row->StableId, Row);
			}
			bRowsHaveMeta = bLoadMeta;
			bRowsValid = true;
		}
		else if (bLoadMeta && !bRowsHaveMeta)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FQueryService::LoadMeta);

			// Into the existing instances, so the graph and every holder see the meta too.
			for (const FRecordPtr& Row : Rows)
			{
				Store->LoadMetaInto(*Row);
			}
			bRowsHaveMeta = true;
		}
		return Rows;
	}

	bool FQueryService::RunQuery(const FQueryNodePtr& ParsedQuery, const FQueryExec& Exec, FQueryResult& Result)
	{
		Result.Matched.Reset();
		Result.TotalMatchCount = 0;
		Result.bTruncated = false;

		// Together, so the per-candidate Evaluate below dereferences WidgetGraph unconditionally.
		if (!Store.IsValid() || !WidgetGraph.IsValid())
		{
			return false;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FQueryService::RunQuery);

		const bool bApplyTextFilter = ParsedQuery.IsValid() && !Query::IsMatchAll(ParsedQuery);

		// Only a query actually reading meta keys needs it, and skipping the load otherwise avoids the whole
		// meta table, the dominant per-query cost.
		const bool bNeedsMeta = bApplyTextFilter && Query::QueryNeedsMeta(ParsedQuery);

		// Relationship terms resolve against the whole-tree graph.
		const bool bUseRelationships = bApplyTextFilter && Query::UsesRelationships(ParsedQuery);

		// A view of the snapshot: nothing below re-reads it, EnsureGraphBuilt asking for no meta.
		const TConstArrayView<FRecordPtr> Candidates = GetRowsView(bNeedsMeta);

		if (bUseRelationships)
		{
			EnsureGraphBuilt();

			// Collecting assigns each node a membership index, and resolving fills its whole-tree set, so
			// each per-candidate test below is an O(1) lookup.
			TArray<const FQueryNode*> RelationshipNodes;
			Query::CollectRelationshipNodes(ParsedQuery, RelationshipNodes);
			WidgetGraph->PrecomputeMembership(RelationshipNodes);
		}

		// The full match set first, since TotalMatchCount needs every match. Paging happens here rather than
		// in the backend's QueryRows, which runs before this pass and would cap the wrong set.
		TArray<FRecordPtr> AllMatched;
		AllMatched.Reserve(Candidates.Num());
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FQueryService::Evaluate);
			for (const FRecordPtr& Candidate : Candidates)
			{
				if (!Candidate.IsValid())
				{
					continue;
				}
				if (bApplyTextFilter && !Query::Evaluate(*ParsedQuery, *Candidate, *WidgetGraph))
				{
					continue;
				}
				AllMatched.Add(Candidate);
			}
		}

		Result.TotalMatchCount = AllMatched.Num();

		// Skip Offset matches, then take at most Limit. bTruncated means matches remain past the returned
		// page: a front skip from Offset is intentional paging, not truncation.
		const int32 Offset = FMath::Clamp(Exec.Offset.Get(0), 0, AllMatched.Num());
		const int32 Remaining = AllMatched.Num() - Offset;
		const int32 Count = Exec.Limit.IsSet() ? FMath::Clamp(Exec.Limit.GetValue(), 0, Remaining) : Remaining;
		Result.bTruncated = (Offset + Count) < AllMatched.Num();

		// The whole set, which is the panel's unpaged refresh, hands the array over rather than copying every
		// shared pointer and touching its refcount.
		if (Offset == 0 && Count == AllMatched.Num())
		{
			Result.Matched = MoveTemp(AllMatched);
			return true;
		}

		Result.Matched.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Result.Matched.Add(AllMatched[Offset + Index]);
		}

		return true;
	}

	bool FQueryService::RunQuery(const FString& QueryText, const FQueryExec& Exec, FQueryResult& Result)
	{
		Result.Error = FText::GetEmpty();

		TValueOrError<FQueryNodePtr, FText> Parsed = Query::Parse(QueryText);
		if (Parsed.HasError())
		{
			Result.Error = Parsed.StealError();
			Result.Matched.Reset();
			Result.TotalMatchCount = 0;
			Result.bTruncated = false;
			return false;
		}
		return RunQuery(Parsed.GetValue(), Exec, Result);
	}

	void FQueryService::BuildQueryResponse(const FQueryResult& Result, FWidgetFinderQueryResponse& OutResponse) const
	{
		// The page is already applied, so Matched is this page and the total is the pre-paging one.
		OutResponse.TotalMatchCount = Result.TotalMatchCount;
		OutResponse.bResultTruncated = Result.bTruncated;

		UE::WidgetHelper::FWidgetRefCache& RefCache = UE::WidgetHelper::FWidgetRefCache::Get();
		static const FName QueryRefPrefix("q");

		OutResponse.Results.Reserve(OutResponse.Results.Num() + Result.Matched.Num());
		for (const FRecordPtr& RecordPtr : Result.Matched)
		{
			if (!RecordPtr.IsValid())
			{
				continue;
			}

			// Skipped once gone, so every row has a usable Ref.
			const FRecord& Record = *RecordPtr;
			const TSharedPtr<const SWidget> Widget = ResolveWidget(Record.StableId).Pin();
			if (!Widget.IsValid())
			{
				continue;
			}

			// The store observes read-only but the action tools mutate, so const is cast away at this boundary.
			// GetOrAssignRef dedups by widget, so the SlateInspectorToolset action tools see one ref per widget.
			const TSharedRef<SWidget> WidgetRef = ConstCastSharedRef<SWidget>(Widget.ToSharedRef());

			FWidgetFinderQueryMatch& Match = OutResponse.Results.AddDefaulted_GetRef();
			Match.Ref = RefCache.GetOrAssignRef(WidgetRef, QueryRefPrefix);
			Match.Type = Record.Type;
			Match.Name = Record.Name;
			Match.Path = Record.Path;
			// The one place the id becomes text, since BlueprintType has no uint64.
			// Hex matches the logs and the panel, where a bit-cast int64 would show up negative.
			Match.StableId = Record.StableId.ToString();
			Match.bVisible = Record.bVisible;
			Match.bDetached = Record.bDetached;
			Match.X = Record.PosX;
			Match.Y = Record.PosY;
			// Absolute, not local, so it shares X/Y's space and the four are one on-screen rect.
			Match.Width = Record.AbsSizeX;
			Match.Height = Record.AbsSizeY;
		}
	}

	int32 FQueryService::RegisterObserver(FQueryNodePtr ParsedQuery, const FWidgetFinderWaitRequest& Request, FOnQueryObserverResolved OnResolved)
	{
		return bStarted ? Observers->Register(MoveTemp(ParsedQuery), Request, MoveTemp(OnResolved)) : INDEX_NONE;
	}

	void FQueryService::UnregisterObserver(int32 ObserverId)
	{
		Observers->Unregister(ObserverId);
	}

	TWeakPtr<const SWidget> FQueryService::ResolveWidget(FWidgetId StableId) const
	{
		return Cache.IsValid() ? Cache->ResolveWidget(StableId) : nullptr;
	}

	void FQueryService::SetHighlight(const TArray<TWeakPtr<const SWidget>>& Widgets)
	{
		if (Highlighter.IsValid())
		{
			Highlighter->SetSelection(Widgets);
		}
	}

	void FQueryService::ClearHighlight()
	{
		if (Highlighter.IsValid())
		{
			Highlighter->ClearSelection();
		}
	}

	FWidgetId FQueryService::GetNeighbourId(FWidgetId StableId, ENeighbourDirection Direction)
	{
		if (!Store.IsValid() || !WidgetGraph.IsValid())
		{
			return FWidgetId();
		}

		// Navigation needs the parent and sibling links even when no relationship query built the graph.
		EnsureGraphBuilt();

		switch (Direction)
		{
		case ENeighbourDirection::Parent:      return WidgetGraph->GetParentId(StableId);
		case ENeighbourDirection::PrevSibling: return WidgetGraph->GetPrevSiblingId(StableId);
		case ENeighbourDirection::NextSibling: return WidgetGraph->GetNextSiblingId(StableId);
		case ENeighbourDirection::FirstChild:  return WidgetGraph->GetFirstChildId(StableId);
		}
		return FWidgetId();
	}

	void FQueryService::QueryOrderedIds(TArray<FWidgetId>& OutIds)
	{
		OutIds.Reset();
		if (!Store.IsValid())
		{
			return;
		}

		// Off the snapshot, so this is a copy of the ids and no store read.
		const TConstArrayView<FRecordPtr> Snapshot = GetRowsView(/*bLoadMeta*/ false);
		OutIds.Reserve(Snapshot.Num());
		for (const FRecordPtr& Row : Snapshot)
		{
			OutIds.Add(Row->StableId);
		}
	}

	bool FQueryService::QueryRow(FWidgetId StableId, FRecord& OutRecord, bool bLoadMeta) const
	{
		return Store.IsValid() && Store->QueryRow(StableId, OutRecord, bLoadMeta);
	}

	void FQueryService::LoadMetaInto(FRecord& Record) const
	{
		if (Store.IsValid())
		{
			Store->LoadMetaInto(Record);
		}
	}
}
