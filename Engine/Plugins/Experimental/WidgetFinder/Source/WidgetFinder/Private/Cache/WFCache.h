// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
// Defines WITH_SLATE_DEBUGGING, so it must be included unconditionally, never from inside the guard it
// defines, or the members below vanish while the .cpp still defines them.
#include "Debugging/SlateDebugging.h"
#include "Delegates/Delegate.h"
#include "Misc/EnumClassFlags.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "WFCoreTypes.h"

class FWeakWidgetPath;
class FWidgetPath;
class SWidget;
struct FFocusEvent;
struct FSlateWidgetInvalidatedArgs;
struct FSlateBeginWidgetPaintArgs;

namespace UE::WidgetFinder
{
	class IStore;
	struct FRecord;
}

namespace UE::WidgetFinder::Private
{
	/** What a flush changed, so a reader holding a copy of the store patches it instead of re-reading. */
	struct FStoreUpdate
	{
		/** Ids written or deleted since the last update, the reader re-queries each to learn which. */
		TSet<FWidgetId> ChangedIds;

		/** Rows were added, removed or re-identified, so result lists and the graph change. */
		bool bStructural = false;

		/** The store was emptied and refilled, so ChangedIds is not a usable diff. */
		bool bReset = false;
	};

	/**
	 * Record states that can change with no invalidation event, so the cache compares them against the live
	 * widget instead. SWidget registers EnabledState and Hovered with EInvalidateWidgetReason::None (most widgets
	 * keep that), and a subtree leaving the visible tree fires nothing.
	 */
	enum class ESilentState : uint8
	{
		None = 0,
		Enabled = 1 << 0,
		Hovered = 1 << 1,
		/** Needs the root walk, so only the reconcile sweep reads it live, never the paint hook. */
		Detached = 1 << 2,
	};
	ENUM_CLASS_FLAGS(ESilentState);

	/**
	 * Keeps the store a self-updating mirror of the live Slate tree. Game thread only.
	 *
	 * Rather than re-walk the tree every tick, it primes once on Start, from the flat widget registry where
	 * available and else a window walk, then listens to FSlateCoreDelegates invalidation and paint events to
	 * re-extract only what changed. A slow-cadence reconcile picks up arranged widgets that fell quiet,
	 * refreshes each row's silent states (`detached`, `enabled`, `hovered`), and prunes rows for destroyed widgets.
	 *
	 * The store admits every widget arranged at least once, never the pooled never-laid-out population, and
	 * never drops an arranged widget merely for detaching. Extraction and writes batch on a throttled ticker.
	 */
	class FCache
	{
	public:
		explicit FCache(IStore& InDB);
		~FCache();

		FCache(const FCache&) = delete;
		FCache& operator=(const FCache&) = delete;

		/** Subscribe to Slate events and prime the store. */
		void Start();

		/** Unsubscribe and clear the cached widget references. */
		void Stop();

		/**
		 * Called every frame by the owner, flushing when a backlog is draining or the cadence has elapsed, else
		 * returning at once. True when the store changed, OutUpdate saying how. Returns rather than broadcasts,
		 * so a consumer tearing the cache down in reaction is never inside one of its member functions.
		 */
		bool Flush(FStoreUpdate& OutUpdate);

		/** Re-prime from the current live tree. Backs the panel's Refresh button. */
		void RequestReprime();

		/** Resolve a stored stable id back to a live widget, for highlighting. */
		TWeakPtr<const SWidget> ResolveWidget(FWidgetId StableId) const;

	private:
		struct FIdentity
		{
			/** Compact hash of Selector, the store's stable id. */
			FWidgetId Id;
			/** The parent's hash key, or invalid for a root. */
			FWidgetId ParentId;
			/** Canonical readable absolute selector path. */
			FString Selector;
			int32 Depth = 0;
			int32 SiblingIndex = INDEX_NONE;
			int32 TypeIndex = INDEX_NONE;
		};

		/** A child's place among its parent's children, overall and among those of its type. */
		struct FChildPosition
		{
			int32 SiblingIndex = INDEX_NONE;
			int32 TypeIndex = INDEX_NONE;
			int32 SameTypeCount = 0;
			FName Type;
		};

		/** One parent's children, indexed in a single pass so a burst over a wide panel is linear, not quadratic. */
		using FChildPositions = TMap<const SWidget*, FChildPosition>;

		/** Per-flush memo for ResolveIdentity: resolved identities plus each visited parent's child positions. */
		struct FIdentityMemo
		{
			TMap<const SWidget*, FIdentity> Identities;
			TMap<const SWidget*, FChildPositions> PositionsByParent;
		};

		/**
		 * What the cache last decided about a widget: the row it wrote, or that the widget is ignored. Both
		 * are worth recording, an unrecorded decision being re-made on every frame the widget paints.
		 */
		struct FKnownWidget
		{
			/** Invalid marks an ignored widget, which owns no row. */
			FWidgetId Id;
			/** Last extracted, so the paint hook and ReconcileSilentState spot a flip without a store read. */
			ESilentState SilentState = ESilentState::None;
			/** Liveness witness: the map's raw-pointer keys dangle, and the allocator reuses addresses. */
			TWeakPtr<const SWidget> Widget;
		};

		void Prime();
		void WalkForPrime(const TSharedRef<SWidget>& Widget);
		void EnqueueDirty(const SWidget* Widget);

		/** The store writes, recording each id into the pending update. */
		void UpsertRow(const FRecord& Record);
		void DeleteRow(FWidgetId StableId);

		/**
		 * Re-extract dirty widgets. True when the flush changed structure, not just a known widget's attributes.
		 * Stops past the flush budget, leaving the rest pending and setting bOutBudgetExhausted.
		 */
		bool ProcessDirty(bool& bOutBudgetExhausted);

		/** Delete rows whose live widget expired. True if it removed anything, which is structural. */
		bool PruneDead();

		/**
		 * Keep each row's stored silent states current. No event reports a widget leaving the visible tree (an
		 * inactive dock tab, a tooltip parked in a hidden window), a same-id reattach, or an enabled or hovered
		 * change on a widget that does not paint, so this sweep re-enqueues whatever flipped since extraction.
		 * Enqueue-only, since ProcessDirty owns the writes, so the result must not feed the flush broadcast.
		 */
		bool ReconcileSilentState();

		/**
		 * Delete store rows no longer tracked in LiveById, enforcing that every stored id is a LiveById key.
		 * Orphans, rows stranded by id reuse during structural churn, are invisible to PruneDead, which only
		 * sweeps LiveById, and would leak until a manual Refresh. Slow cadence, true if it removed any.
		 */
		bool ReconcileOrphans();

		/**
		 * This widget's entry, or null when absent or stale. The single is-known test: a false positive hides
		 * the widget from the store until something invalidates it, which for one that paints once is never.
		 */
		const FKnownWidget* FindKnown(const SWidget* Widget) const;

		/** Drop entries describing no row, whose widget died or whose id left LiveById. Both block discovery. */
		void SweepKnown();

		/** The visible top-level windows reachability is judged against. Empty when Slate is down. */
		void CollectVisibleRoots(TSet<const SWidget*>& OutRoots) const;

		/**
		 * Widget's topmost ancestor, memoized so shared ancestry costs O(1) amortized.
		 *
		 * The single source of truth for tree position: `detached` is that root not being a visible window,
		 * and WindowTitle is read off the same root, so one walk answers both and they cannot disagree.
		 * ExtractRecord stores the state and ReconcileSilentState detects flips from it, so a disagreement
		 * would re-enqueue every widget forever.
		 */
		static const SWidget* FindRoot(const SWidget& Widget, TMap<const SWidget*, const SWidget*>& Memo);

		/**
		 * The silent states readable off the widget alone, every bit but Detached. ExtractRecord stores exactly
		 * these reads, so the paint hook and the sweep never disagree with a fresh extraction.
		 */
		static ESilentState ReadWidgetSilentState(const SWidget& Widget);

		/** The silent states a record stored, to compare against later live reads. */
		static ESilentState GetSilentState(const FRecord& Record);

#if WITH_SLATE_DEBUGGING
		/**
		 * Enqueues non-ignored widgets from FSlateDebugging::GetAllWidgets() that KnownIds has not seen, so
		 * widgets which never paint or invalidate (background tabs, collapsed content) still reach the store
		 * without a manual Refresh. No reachability gate: a detached widget is added carrying that state.
		 * Enqueue-only, so the result must not feed the flush broadcast.
		 */
		bool DiscoverNewWidgets();
#endif

		/**
		 * True if the widget or any ancestor carries the IgnoreWidgetTreeTag, excluding it and its subtree.
		 * The tool tags its own UI so the cache never mirrors itself back, and any widget can opt out the
		 * same way with only a SlateCore include. Memoized per flush.
		 */
		bool IsIgnored(const SWidget& Widget, TMap<const SWidget*, bool>& Memo) const;

		FIdentity ResolveIdentity(const SWidget& Widget, FIdentityMemo& Memo) const;

		/** Child's position under Parent, indexing all of Parent's children on the first ask per flush. */
		static FChildPosition FindChildPosition(const SWidget& Parent, const SWidget& Child, FIdentityMemo& Memo);

		/** Copy the widget's metadata into OutRecord. VisibleRoots and RootMemo back its `detached`. */
		void ExtractRecord(
			const SWidget& Widget,
			const FIdentity& Identity,
			const TSet<const SWidget*>& VisibleRoots,
			TMap<const SWidget*, const SWidget*>& RootMemo,
			FRecord& OutRecord) const;

		void HandleWidgetInvalidated(const FSlateWidgetInvalidatedArgs& Args);
		void HandleBeginWidgetPaint(const FSlateBeginWidgetPaintArgs& Args);

		/** Re-extract the widgets losing and gaining focus: a focus change is not reliably invalidated. */
		void HandleFocusChanging(
			const FFocusEvent& FocusEvent,
			const FWeakWidgetPath& OldFocusedWidgetPath,
			const TSharedPtr<SWidget>& OldFocusedWidget,
			const FWidgetPath& NewFocusedWidgetPath,
			const TSharedPtr<SWidget>& NewFocusedWidget);

		FDelegateHandle InvalidateHandle;
		FDelegateHandle PaintHandle;
		FDelegateHandle FocusHandle;

		IStore& DB;

		/** Widgets seen via events that still need re-extraction on the next flush. */
		TSet<TWeakPtr<const SWidget>> PendingDirty;

		/** Parents with a ChildOrder invalidation, their children walked on the next flush rather than mid-event. */
		TSet<TWeakPtr<const SWidget>> PendingChildOrder;

		/** Widgets already decided about, stored or ignored, doubling as the is-known test via FindKnown. */
		TMap<const SWidget*, FKnownWidget> KnownIds;

		/** Stable id to live widget, for highlight resolution and prune sweeps. */
		TMap<FWidgetId, TWeakPtr<const SWidget>> LiveById;

		int64 FlushFrame = 0;

		double LastFlushSeconds = 0.0;

		/** The last flush ran out of budget, so the next frame flushes again instead of waiting out the cadence. */
		bool bDrainingBacklog = false;

		/** Flushes since the last orphan reconciliation, which runs on a slow cadence. */
		int32 FlushesSinceReconcile = 0;

		/** Orphans only form during structural ops, so the sweep is skipped while this is false. */
		bool bStructuralSinceReconcile = false;

		/** Everything written since the last broadcast, which hands it over. */
		FStoreUpdate PendingUpdate;

		bool bReprimePending = false;
		bool bStarted = false;
	};
}
