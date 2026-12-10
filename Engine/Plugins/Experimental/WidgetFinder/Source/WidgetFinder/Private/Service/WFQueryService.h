// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "Query/WFQuery.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "WFCoreRecord.h"
#include "WFCoreTypes.h"
#include "WFTypes.h"

class SWidget;

namespace UE::WidgetFinder
{
	class IStore;
}

namespace UE::WidgetFinder::Private
{
	class FCache;
	class FHighlighter;
	class FObserverRegistry;
	class FGraph;
	struct FStoreUpdate;

	/**
	 * Notifies that an observer resolved: condition met, timed out, cancelled, or failed to register.
	 * A false bSuccess carries the reason in ErrorMessage and no results.
	 */
	DECLARE_DELEGATE_OneParam(FOnQueryObserverResolved, const FWidgetFinderWaitResponse& /*Response*/);

	/**
	 * Inputs beyond the query itself, pagination only today, but a struct so options can be added without
	 * touching every call site. Unset Limit returns every match, unset or non-positive Offset starts at the first.
	 */
	struct FQueryExec
	{
		TOptional<int32> Limit;
		TOptional<int32> Offset;

		/** The request's paging. A negative Limit means no cap, a non-positive Offset starts at the first match. */
		static FQueryExec FromRequest(const FWidgetFinderQueryRequest& Request);
	};

	/** Results of a query. TotalMatchCount is the count before paging, so a caller can drive a page UI. */
	struct FQueryResult
	{
		/** The page of matched records. */
		TArray<FRecordPtr> Matched;

		int32 TotalMatchCount = 0;

		/** True when Limit truncated the page. */
		bool bTruncated = false;

		/** The string overload's parse error, set when RunQuery returns false. */
		FText Error;
	};

	/** Which neighbour GetNeighbourId returns, mirroring the panel's tree-navigation buttons. */
	enum class ENeighbourDirection : uint8
	{
		Parent,
		PrevSibling,
		NextSibling,
		FirstChild,
	};

	/**
	 * The shared query engine: owns the active storage backend, the cache mirroring the live Slate tree, the
	 * whole-tree relationship graph and the highlighter. Game thread only.
	 *
	 * One core driven by both the browser panel and the agent and developer entry points, so a process has
	 * exactly one store, cache, backend and highlight.
	 * Owned lazily by UWidgetFinderSubsystem for the session, never instantiated by consumers.
	 */
	class FQueryService
	{
	public:
		FQueryService();
		~FQueryService();

		FQueryService(const FQueryService&) = delete;
		FQueryService& operator=(const FQueryService&) = delete;

		/**
		 * Open the best available backend, enable the highlighter and begin scanning. No-op if already
		 * started. A start primes from the whole live tree before resuming incremental updates, so starting
		 * after a Stop behaves like the panel's Refresh.
		 */
		void Start();

		/**
		 * Stop scanning and close the store, which empties it. Pending observers are cancelled with a reason
		 * rather than left to time out, and the highlight is dropped.
		 * No-op if not started, and Start can be called again afterwards.
		 */
		void Stop();

		/** Is the service scanning, so between a Start and a Stop? */
		bool IsRunning() const { return bStarted; }

		/** Switch to another registered backend, re-scanning into it. No-op while stopped. */
		void SwitchBackend(FName NewBackendId);

		/** Id of the backend currently backing the service, or empty if none could be created. */
		FName GetActiveBackendId() const { return ActiveBackendId; }

		/** Re-prime from the live tree on the next cache tick. Backs the panel's Refresh button. */
		void RequestReprime();

		/**
		 * Read the store, build the relationship graph if the query needs one, evaluate per record, then page.
		 * Returns false only when the service is stopped, a pre-parsed query being unable to fail itself.
		 */
		bool RunQuery(const FQueryNodePtr& ParsedQuery, const FQueryExec& Exec, FQueryResult& Result);

		/**
		 * Returns false when non-empty input fails to parse, a parse error matching nothing, or when no store
		 * is open, filling Result.Error with the reason.
		 */
		bool RunQuery(const FString& QueryText, const FQueryExec& Exec, FQueryResult& Result);

		/**
		 * Fills the response's results and paging from a query result, minting a WidgetHelper ref per live match.
		 * Shared by the subsystem's Query and the observer registry, so both answer identically.
		 */
		void BuildQueryResponse(const FQueryResult& Result, FWidgetFinderQueryResponse& OutResponse) const;

		/**
		 * Takes a pre-parsed query, since the subsystem parses and reports syntax errors.
		 * Returns the observer id, or INDEX_NONE while stopped.
		 */
		int32 RegisterObserver(FQueryNodePtr ParsedQuery, const FWidgetFinderWaitRequest& Request, FOnQueryObserverResolved OnResolved);

		/** Remove a query observer by id. No-op if the id is unknown. */
		void UnregisterObserver(int32 ObserverId);

		/** Resolve a stored stable id back to its live widget, or an invalid ptr if it is gone. */
		TWeakPtr<const SWidget> ResolveWidget(FWidgetId StableId) const;

		/** Outline these widgets in their owning windows. An empty array clears. */
		void SetHighlight(const TArray<TWeakPtr<const SWidget>>& Widgets);

		/** Clear the current highlight. */
		void ClearHighlight();

		/** The stable id of a widget's neighbour, or empty if there is no such neighbour. */
		FWidgetId GetNeighbourId(FWidgetId StableId, ENeighbourDirection Direction);

		/** The active store, or null if no backend could be created. */
		IStore* GetStore() const { return Store.Get(); }

		/** Every stable id in display order, for cheap change-detection in the panel. */
		void QueryOrderedIds(TArray<FWidgetId>& OutIds);

		/**
		 * One record by stable id, false when the store has no such row. For refreshing a row already on
		 * screen, where re-reading the whole store to find it again would dominate.
		 */
		bool QueryRow(FWidgetId StableId, FRecord& OutRecord, bool bLoadMeta = true) const;

		/** Fill a record's meta on demand, since the list query skips meta on the hot path. */
		void LoadMetaInto(FRecord& Record) const;

		/**
		 * Fired on the game thread after the cache flushes a change to the store, true for a structural
		 * change. A re-broadcast of the cache's own event, so consumers depend only on the service.
		 */
		DECLARE_MULTICAST_DELEGATE_OneParam(FOnStoreUpdated, bool /*bStructuralChange*/);
		FOnStoreUpdated::RegistrationType& OnStoreUpdated() { return StoreUpdatedEvent; }

	private:
		/**
		 * Shared by Stop and the destructor. Stop adds the update broadcast on top, which a destructor must
		 * not hand to listeners of a service already going away.
		 */
		void Teardown();

		bool CreateAndStartBackend(FName BackendId);

		/** Start the highest-priority backend that actually opens, trying each in turn. False if none did. */
		bool StartBestAvailableBackend();

		void ShutdownBackend();

		/** React to the cache flushing: patch the snapshot, mark the graph dirty if structural, re-broadcast. */
		void HandleCacheUpdated(const FStoreUpdate& Update);

		/** Re-query each changed id into the snapshot: update in place, insert in order, or remove. */
		void PatchRows(const FStoreUpdate& Update);

		/** Fall back to the default backend if the active one was unregistered. */
		void HandleBackendsChanged();

		/** Every frame while started, driving the cache's flush. */
		bool Tick(float DeltaTime);

		/** Rebuild the whole-tree relationship graph from the row snapshot, if a change invalidated it. */
		void EnsureGraphBuilt();

		/**
		 * The whole store in display order, read once and then patched from each flush's update,
		 * so a query never re-reads the store. Meta is loaded into the same instances only once a query needs it.
		 */
		TConstArrayView<FRecordPtr> GetRowsView(bool bLoadMeta);

		TUniquePtr<IStore> Store;
		TUniquePtr<FCache> Cache;
		TUniquePtr<FGraph> WidgetGraph;
		TUniquePtr<FHighlighter> Highlighter;
		TUniquePtr<FObserverRegistry> Observers;
		FTSTicker::FDelegateHandle FlushTickerHandle;

		FName ActiveBackendId;

		FOnStoreUpdated StoreUpdatedEvent;

		/** Shared with the graph and with callers, who treat a record as read-only. See GetRowsView. */
		TArray<FRecordPtr> Rows;

		/** The same records by id, for PatchRows. */
		TMap<FWidgetId, FRecordPtr> RowById;

		/** False until the first read, and again whenever the store changed under Rows without an update. */
		bool bRowsValid = false;

		bool bRowsHaveMeta = false;

		/** Set on a structural store change, so the graph rebuilds on next use. */
		bool bGraphDirty = true;

		bool bStarted = false;
	};
}
