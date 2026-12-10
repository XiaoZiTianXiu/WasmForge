// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cache/WFCache.h"
#include "Cache/WFIdentity.h"
#include "CoreGlobals.h"
#include "Debugging/SlateDebugging.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "IWFCoreStore.h"
#include "Layout/Children.h"
#include "Layout/Geometry.h"
#include "Math/UnrealMathUtility.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SlateCoreDelegates.h"
#include "Traits/WFTraitRegistry.h"
#include "Types/ISlateMetaData.h"
#include "Types/NavigationMetaData.h"
#include "Types/ReflectionMetadata.h"
#include "UObject/NameTypes.h"
#include "WFCoreRecord.h"
#include "WFLog.h"
#include "WFTags.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetFinder::Private
{
	namespace Cache
	{
		/** Flush cadence: changed widgets are re-extracted at most this often. */
		static TAutoConsoleVariable<float> CVarFlushIntervalSeconds(
			TEXT("WidgetFinder.FlushIntervalSeconds"),
			0.4f,
			TEXT("Seconds between Widget Finder cache flushes. Changed widgets are re-extracted and written to the store at most this often: lower is more live, higher batches more per transaction."),
			ECVF_Default);

		static float GetFlushIntervalSeconds()
		{
			return FMath::Max(CVarFlushIntervalSeconds.GetValueOnGameThread(), 0.0f);
		}

		/** Per-flush extraction budget: a window opening dirties thousands of widgets, spread over frames rather than one. */
		static TAutoConsoleVariable<float> CVarFlushBudgetSeconds(
			TEXT("WidgetFinder.FlushBudgetSeconds"),
			0.004f,
			TEXT("Seconds of widget extraction one Widget Finder cache flush may spend before deferring the rest to the next frame. 0 drains everything in one flush."),
			ECVF_Default);

		static double GetFlushBudgetSeconds()
		{
			return FMath::Max(CVarFlushBudgetSeconds.GetValueOnGameThread(), 0.0f);
		}

		/** Flushes between the reconcile sweeps: integrity checks, kept off the per-flush fast path. */
		static TAutoConsoleVariable<int32> CVarReconcileEveryNFlushes(
			TEXT("WidgetFinder.ReconcileEveryNFlushes"),
			5,
			TEXT("Widget Finder cache flushes between two reconcile sweeps (detached state, orphan rows, undiscovered widgets). Lower catches drift sooner at a linear cost per sweep."),
			ECVF_Default);

		static int32 GetReconcileEveryNFlushes()
		{
			return FMath::Max(CVarReconcileEveryNFlushes.GetValueOnGameThread(), 1);
		}

		/**
		 * The store admits only arranged widgets. The live registry also surfaces pooled ones, constructed
		 * but never laid out, carrying 0,0 geometry, unactionable and with no tree position to build an id
		 * from. Such a widget joins the store the moment it first paints.
		 */
		static bool HasBeenArranged(const SWidget& Widget)
		{
			return Widget.HasEverPainted();
		}

		static FString GetReflectionName(const SWidget& Widget)
		{
			const TSharedPtr<FReflectionMetaData> Meta = Widget.GetMetaData<FReflectionMetaData>();
			if (Meta.IsValid() && Meta->Name != NAME_None)
			{
				return Meta->Name.ToString();
			}
			return FString();
		}

		/**
		 * A stable, readable anchor for a selector segment: reflection name, else a tag, else nothing, the
		 * segment then relying on type and nthtype. Never content such as text or a brush, since the selector
		 * hash is the primary key and anchoring on content would change a widget's id every time its text
		 * did. Content stays queryable through the meta.
		 */
		static void GetBestAnchor(const SWidget& Widget, FString& OutKey, FString& OutValue)
		{
			OutKey.Reset();
			OutValue.Reset();

			const FString Name = GetReflectionName(Widget);
			if (!Name.IsEmpty())
			{
				OutKey = TEXT("name");
				OutValue = Name;
				return;
			}

			for (const TSharedRef<FTagMetaData>& Tag : Widget.GetAllMetaData<FTagMetaData>())
			{
				if (!Tag->Tag.IsNone())
				{
					OutKey = TEXT("tag");
					OutValue = Tag->Tag.ToString();
					return;
				}
			}
		}
	}

	FCache::FCache(IStore& InDB)
		: DB(InDB)
	{
	}

	FCache::~FCache()
	{
		Stop();
	}

	void FCache::Start()
	{
		if (bStarted)
		{
			return;
		}
		bStarted = true;

		InvalidateHandle = FSlateCoreDelegates::OnWidgetInvalidated().AddRaw(this, &FCache::HandleWidgetInvalidated);
		PaintHandle = FSlateCoreDelegates::OnBeginWidgetPaint().AddRaw(this, &FCache::HandleBeginWidgetPaint);
		if (FSlateApplication::IsInitialized())
		{
			FocusHandle = FSlateApplication::Get().OnFocusChanging().AddRaw(this, &FCache::HandleFocusChanging);
		}

		LastFlushSeconds = 0.0;
		bDrainingBacklog = false;

		Prime();
	}

	void FCache::Stop()
	{
		if (!bStarted)
		{
			return;
		}
		bStarted = false;

		if (InvalidateHandle.IsValid())
		{
			FSlateCoreDelegates::OnWidgetInvalidated().Remove(InvalidateHandle);
			InvalidateHandle.Reset();
		}
		if (PaintHandle.IsValid())
		{
			FSlateCoreDelegates::OnBeginWidgetPaint().Remove(PaintHandle);
			PaintHandle.Reset();
		}
		if (FocusHandle.IsValid())
		{
			// The delegate dies with the application, so there is nothing to remove from after its shutdown.
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().OnFocusChanging().Remove(FocusHandle);
			}
			FocusHandle.Reset();
		}

		PendingDirty.Reset();
		PendingChildOrder.Reset();
		KnownIds.Reset();
		LiveById.Reset();
		FlushesSinceReconcile = 0;
		bStructuralSinceReconcile = false;
		PendingUpdate = FStoreUpdate();
		bDrainingBacklog = false;
		// Else the next Start's own prime is immediately repeated by the first tick after it.
		bReprimePending = false;
	}

	void FCache::RequestReprime()
	{
		bReprimePending = true;
	}

	bool FCache::Flush(FStoreUpdate& OutUpdate)
	{
		const double Now = FPlatformTime::Seconds();
		if (!bDrainingBacklog && !bReprimePending
			&& Now - LastFlushSeconds < UE::WidgetFinder::Private::Cache::GetFlushIntervalSeconds())
		{
			return false;
		}
		LastFlushSeconds = Now;

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::Flush);

		if (bReprimePending)
		{
			bReprimePending = false;
			Prime();
			// So the re-primed backlog drains from next frame at the budget rather than waiting out a cadence.
			bDrainingBacklog = true;
			return false;
		}

		bool bBudgetExhausted = false;
		DB.BeginTransaction();
		bool bStructural = ProcessDirty(bBudgetExhausted);
		bStructural |= PruneDead();
		bStructuralSinceReconcile |= bStructural;

		// After ProcessDirty and PruneDead, so LiveById already reflects this flush's adds and removes.
		// Not after a cut-short flush: the sweeps compare the store against the live tree, which the still-pending
		// widgets would make disagree, and they run again once the backlog has drained.
		bool bSwept = false;
		if (!bBudgetExhausted && ++FlushesSinceReconcile >= UE::WidgetFinder::Private::Cache::GetReconcileEveryNFlushes())
		{
			FlushesSinceReconcile = 0;

			// First, so both sweeps below read a clean map. PruneDead alone cannot keep it so: it returns early
			// when nothing expired, and a widget replaced by another of the same id expires no LiveById entry.
			SweepKnown();

			// Widgets that left or rejoined the visible tree, or changed enabled or hovered state while not
			// painting, with no per-widget event. Deliberately NOT folded into bSwept: it only enqueues, so nothing
			// is stored this cycle and the next flush's ProcessDirty re-extracts and broadcasts.
			ReconcileSilentState();

			// Orphan rows PruneDead cannot see. Skipping the O(N) sweep when nothing structural happened
			// keeps idle and attribute-only churn free.
			if (bStructuralSinceReconcile)
			{
				bSwept |= ReconcileOrphans();
				bStructuralSinceReconcile = false;
			}

#if WITH_SLATE_DEBUGGING
			// So widgets that never paint or invalidate still appear without a manual Refresh.
			// Unconditional, since a new widget carries no prior structural signal, and NOT folded into
			// bSwept for the same enqueue-only reason as above.
			DiscoverNewWidgets();
#endif
		}

		DB.CommitTransaction();

		// A cut-short flush resumes next frame, so a burst drains in frames rather than cadences.
		bDrainingBacklog = bBudgetExhausted;

		// Only when something changed: a no-op sweep triggering RebuildVisibleRows would flicker and steal an open combo's focus.
		// Every write records its id, so pending ids are the change test. The structural flag lets the UI skip list rebuilds on attribute-only churn.
		if (PendingUpdate.bReset || !PendingUpdate.ChangedIds.IsEmpty())
		{
			PendingUpdate.bStructural |= bStructural || bSwept;
			OutUpdate = MoveTemp(PendingUpdate);
			PendingUpdate = FStoreUpdate();
			return true;
		}
		return false;
	}

	void FCache::Prime()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::Prime);

		KnownIds.Reset();
		LiveById.Reset();
		PendingDirty.Reset();
		PendingChildOrder.Reset();
		FlushesSinceReconcile = 0;
		bStructuralSinceReconcile = false;
		DB.ClearAll();
		// Readers hold copies of the old store, so the next broadcast tells them to start over.
		PendingUpdate = FStoreUpdate();
		PendingUpdate.bReset = true;
		PendingUpdate.bStructural = true;

		// So a manual Refresh picks up styles registered since the last prime.
		FTraitRegistry::Get().InvalidateStyleIndex();

#if WITH_SLATE_DEBUGGING
		// Empty unless the engine is built with UE_SLATE_WITH_MEMBER_ATTRIBUTE_DEBUGGING=1 (see DiscoverNewWidgets),
		// so the window walk below is the normal path and a prime reaches only the visible tree.
		const TArray<const SWidget*>& AllWidgets = FSlateDebugging::GetAllWidgets();
		if (!AllWidgets.IsEmpty())
		{
			// ProcessDirty re-checks, but gating here avoids enqueuing the large never-painted population
			// only to drop it.
			int32 Enqueued = 0;
			for (const SWidget* Widget : AllWidgets)
			{
				if (Widget && UE::WidgetFinder::Private::Cache::HasBeenArranged(*Widget))
				{
					EnqueueDirty(Widget);
					++Enqueued;
				}
			}
			UE_LOGF(LogWidgetFinder, Log, "Primed from widget registry: %d arranged of %d widgets", Enqueued, AllWidgets.Num());
			return;
		}
#endif

		// Fallback: a one-time walk of the live window tree.
		if (FSlateApplication::IsInitialized())
		{
			TArray<TSharedRef<SWindow>> Windows;
			FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
			for (const TSharedRef<SWindow>& Window : Windows)
			{
				WalkForPrime(Window);
			}
			UE_LOGF(LogWidgetFinder, Log, "Primed from window walk: %d top-level windows", Windows.Num());
		}
	}

	void FCache::WalkForPrime(const TSharedRef<SWidget>& Widget)
	{
		// Recurse regardless, so an arranged child under an unpainted wrapper is still reached.
		if (UE::WidgetFinder::Private::Cache::HasBeenArranged(Widget.Get()))
		{
			EnqueueDirty(&Widget.Get());
		}

		// GetChildren omits some wrapper children, which left static widgets out of the prime in retained mode.
		FChildren* Children = Widget->Debug_GetChildrenForReflector();
		if (!Children)
		{
			return;
		}

		const int32 Num = Children->Num();
		for (int32 Index = 0; Index < Num; ++Index)
		{
			WalkForPrime(Children->GetChildAt(Index));
		}
	}

	void FCache::UpsertRow(const FRecord& Record)
	{
		DB.UpsertWidget(Record);
		PendingUpdate.ChangedIds.Add(Record.StableId);
	}

	void FCache::DeleteRow(FWidgetId StableId)
	{
		DB.DeleteWidget(StableId);
		PendingUpdate.ChangedIds.Add(StableId);
	}

	void FCache::EnqueueDirty(const SWidget* Widget)
	{
		// AsWeak asserts on a widget with no shared instance, and the global registry the prime walks can
		// hold widgets never wrapped in a TSharedPtr.
		if (Widget && Widget->DoesSharedInstanceExist())
		{
			PendingDirty.Add(Widget->AsWeak());
		}
	}

	bool FCache::ProcessDirty(bool& bOutBudgetExhausted)
	{
		bOutBudgetExhausted = false;
		if (PendingDirty.IsEmpty())
		{
			return false;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::ProcessDirty);

		const double StartSeconds = FPlatformTime::Seconds();
		const double BudgetSeconds = UE::WidgetFinder::Private::Cache::GetFlushBudgetSeconds();
		++FlushFrame;
		FIdentityMemo Memo;

		// Keeps IsIgnored's ancestor walk O(1) amortized across the many dirty widgets one subtree produces.
		TMap<const SWidget*, bool> IgnoreMemo;

		// Back each record's `detached` state and window title. Built once per flush and shared, after the
		// early-return above so idle flushes stay free.
		TSet<const SWidget*> VisibleRoots;
		CollectVisibleRoots(VisibleRoots);
		TMap<const SWidget*, const SWidget*> RootMemo;

		// Set when this flush adds, removes or re-identifies a row, so the result list changes.
		bool bStructural = false;

		// A work queue, not a flat pass: an id change is a structural move, leaving descendants' selectors
		// and ParentIds stale, so their children are pushed to re-extract in the same flush. A visited set
		// processes each once and the cascade only flows downward, so it terminates. An unchanged id, the
		// common case, never cascades.
		TArray<TWeakPtr<const SWidget>> WorkQueue = PendingDirty.Array();
		PendingDirty.Reset();

		TSet<const SWidget*> Visited;
		Visited.Reserve(WorkQueue.Num());

		// Push a widget's children for re-extraction, after a change that leaves their rows stale.
		auto EnqueueChildren = [&WorkQueue](const SWidget& Parent)
		{
			if (FChildren* Children = const_cast<SWidget&>(Parent).Debug_GetChildrenForReflector())
			{
				const int32 Num = Children->Num();
				for (int32 ChildIndex = 0; ChildIndex < Num; ++ChildIndex)
				{
					SWidget& Child = Children->GetChildAt(ChildIndex).Get();
					if (Child.DoesSharedInstanceExist())
					{
						WorkQueue.Add(Child.AsWeak());
					}
				}
			}
		};

		for (const TWeakPtr<const SWidget>& WeakParent : PendingChildOrder)
		{
			if (const TSharedPtr<const SWidget> Parent = WeakParent.Pin())
			{
				EnqueueChildren(*Parent);
			}
		}
		PendingChildOrder.Reset();

		// Drop the row a widget stopped owning, unless another widget already claimed the id this flush,
		// eg: two same-type siblings trading places, where the first one processed wrote the id the second leaves.
		auto ReleaseId = [this](FWidgetId Id, const SWidget& Widget)
		{
			const TWeakPtr<const SWidget>* Owner = LiveById.Find(Id);
			if (Owner == nullptr || Owner->HasSameObject(&Widget))
			{
				DeleteRow(Id);
				LiveById.Remove(Id);
			}
		};

		for (int32 Index = 0; Index < WorkQueue.Num(); ++Index)
		{
			const TSharedPtr<const SWidget> Pinned = WorkQueue[Index].Pin();
			if (!Pinned.IsValid())
			{
				continue;
			}

			const SWidget& Widget = *Pinned;

			bool bAlreadyVisited = false;
			Visited.Add(&Widget, &bAlreadyVisited);
			if (bAlreadyVisited)
			{
				continue;
			}

			// Notably our own UI: else the trait reads our list cells back into the store, growing every refresh.
			if (IsIgnored(Widget, IgnoreMemo))
			{
				// A widget stored before it became ignored (reparented under our own UI, or tagged after its
				// first extraction) drops its row now, or it would stay queryable until destroyed. Its subtree
				// is ignored with it, so the children follow, each dropping its own row through this branch.
				const FKnownWidget* PrevIgnored = FindKnown(&Widget);
				if (PrevIgnored != nullptr && PrevIgnored->Id.IsValid())
				{
					ReleaseId(PrevIgnored->Id, Widget);
					bStructural = true;
					EnqueueChildren(Widget);
				}

				// Recorded id-less, or the paint hook re-enqueues our own UI every frame it paints, leaving
				// PendingDirty never empty and the store never idle while the panel is open.
				KnownIds.Add(&Widget, FKnownWidget{ FWidgetId(), ESilentState::None, WorkQueue[Index] });
				continue;
			}

			// The single admission gate, however a widget got enqueued. The paint hook re-enqueues on the
			// frame it paints, so a genuine widget joins one flush later.
			if (!UE::WidgetFinder::Private::Cache::HasBeenArranged(Widget))
			{
				continue;
			}

			const FIdentity Identity = ResolveIdentity(Widget, Memo);
			if (!Identity.Id.IsValid())
			{
				continue;
			}

			FRecord Record;
			ExtractRecord(Widget, Identity, VisibleRoots, RootMemo, Record);
			UpsertRow(Record);

			// On an id change, drop the row this widget used to own, so the store accumulates no orphans for
			// a live widget, PruneDead only catching dead ones. Read Prev before the Add below, which rehashes.
			// Through FindKnown, or a stale entry would have us delete another widget's id. An id-less one is
			// an ignore marker, so a widget that stops being ignored counts as first-time, not as an id change.
			const FKnownWidget* Prev = FindKnown(&Widget);
			const bool bHadRow = Prev != nullptr && Prev->Id.IsValid();

			bool bIdChanged = false;
			if (bHadRow && Prev->Id != Identity.Id)
			{
				bIdChanged = true;
				ReleaseId(Prev->Id, Widget);
			}

			// A first-time widget or an id change moves the list's identity columns, so it is structural.
			// Re-extracting a known widget under the same id only refreshes unshown attributes.
			if (!bHadRow || bIdChanged)
			{
				bStructural = true;
			}

			KnownIds.Add(&Widget, FKnownWidget{ Identity.Id, GetSilentState(Record), WorkQueue[Index] });
			LiveById.Add(Identity.Id, WorkQueue[Index]);

			// The widget moved, so descendants' selectors, built from the ancestor path, and ParentIds are
			// stale. Without this, re-docking a subtree orphans its inner widgets until a manual refresh.
			if (bIdChanged)
			{
				EnqueueChildren(Widget);
			}

			// Only a stored row can blow the budget, what remains goes back to pending for the next flush.
			if (BudgetSeconds > 0.0 && FPlatformTime::Seconds() - StartSeconds > BudgetSeconds)
			{
				for (int32 Remaining = Index + 1; Remaining < WorkQueue.Num(); ++Remaining)
				{
					PendingDirty.Add(WorkQueue[Remaining]);
				}
				bOutBudgetExhausted = true;
				break;
			}
		}

		return bStructural;
	}

	bool FCache::PruneDead()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::PruneDead);

		TArray<FWidgetId> DeadIds;
		for (const TPair<FWidgetId, TWeakPtr<const SWidget>>& Entry : LiveById)
		{
			if (!Entry.Value.IsValid())
			{
				DeadIds.Add(Entry.Key);
			}
		}

		if (DeadIds.IsEmpty())
		{
			return false;
		}

		for (const FWidgetId DeadId : DeadIds)
		{
			DeleteRow(DeadId);
			LiveById.Remove(DeadId);
		}

		SweepKnown();
		return true;
	}

	const FCache::FKnownWidget* FCache::FindKnown(const SWidget* Widget) const
	{
		const FKnownWidget* Known = KnownIds.Find(Widget);

		// SweepKnown drops stale entries, not this, which stays const for the paint hook. IsValid does not
		// pin, so a probe costs about what the raw Find did.
		return (Known != nullptr && Known->Widget.IsValid()) ? Known : nullptr;
	}

	void FCache::SweepKnown()
	{
		// Two ways an entry stops describing a row, both of which gate its widget out of discovery: the widget
		// died, leaving an address a new widget can land on and read as already known, or its id left LiveById,
		// taken over by another widget resolving to the same one. An ignore marker names no row, so only death retires it.
		for (TMap<const SWidget*, FKnownWidget>::TIterator It(KnownIds); It; ++It)
		{
			const FKnownWidget& Known = It.Value();
			if (!Known.Widget.IsValid() || (Known.Id.IsValid() && !LiveById.Contains(Known.Id)))
			{
				It.RemoveCurrent();
			}
		}
	}

	void FCache::CollectVisibleRoots(TSet<const SWidget*>& OutRoots) const
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::CollectVisibleRoots);

		OutRoots.Reset();
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		// The roots a re-prime would walk. A tracked widget is present exactly when its topmost ancestor is one of these.
		TArray<TSharedRef<SWindow>> VisibleWindows;
		FSlateApplication::Get().GetAllVisibleWindowsOrdered(VisibleWindows);
		OutRoots.Reserve(VisibleWindows.Num());
		for (const TSharedRef<SWindow>& Window : VisibleWindows)
		{
			OutRoots.Add(&Window.Get());
		}
	}

	const SWidget* FCache::FindRoot(const SWidget& Widget, TMap<const SWidget*, const SWidget*>& Memo)
	{
		// Memoized so shared ancestry across the many tested widgets is O(1) amortized, the same shape as
		// IsIgnored's walk, and each step pins a shared pointer so the saved walks are not free.
		TArray<const SWidget*, TInlineAllocator<32>> Chain;
		const SWidget* Root = &Widget;
		for (;;)
		{
			if (const SWidget* const* Cached = Memo.Find(Root))
			{
				Root = *Cached;
				break;
			}
			Chain.Add(Root);

			const SWidget* Parent = Root->GetParentWidget().Get();
			if (Parent == nullptr)
			{
				break;
			}
			Root = Parent;
		}
		for (const SWidget* Node : Chain)
		{
			Memo.Add(Node, Root);
		}
		return Root;
	}

	ESilentState FCache::ReadWidgetSilentState(const SWidget& Widget)
	{
		ESilentState State = ESilentState::None;
		if (Widget.IsEnabled())
		{
			State |= ESilentState::Enabled;
		}
		if (Widget.IsHovered())
		{
			State |= ESilentState::Hovered;
		}
		return State;
	}

	ESilentState FCache::GetSilentState(const FRecord& Record)
	{
		ESilentState State = ESilentState::None;
		if (Record.bEnabled)
		{
			State |= ESilentState::Enabled;
		}
		if (Record.bHovered)
		{
			State |= ESilentState::Hovered;
		}
		if (Record.bDetached)
		{
			State |= ESilentState::Detached;
		}
		return State;
	}

	bool FCache::ReconcileSilentState()
	{
		if (LiveById.IsEmpty() || !FSlateApplication::IsInitialized())
		{
			return false;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::ReconcileSilentState);

		TSet<const SWidget*> VisibleRoots;
		CollectVisibleRoots(VisibleRoots);

		TMap<const SWidget*, const SWidget*> RootMemo;

		// Re-enqueue every widget whose live silent state differs from the last extracted one. No event reports a
		// departing tab subtree, a same-id reattach, or an enabled or hovered change on a widget that does not paint,
		// so walking all of LiveById is the only way to converge. Uses the SAME root primitive ExtractRecord does,
		// or a re-extract would disagree and re-enqueue forever.
		int32 Enqueued = 0;
		for (const TPair<FWidgetId, TWeakPtr<const SWidget>>& Entry : LiveById)
		{
			const TSharedPtr<const SWidget> Pinned = Entry.Value.Pin();
			if (!Pinned.IsValid())
			{
				continue; // expired: PruneDead owns these
			}

			const SWidget* Widget = Pinned.Get();
			const FKnownWidget* Known = FindKnown(Widget);
			if (Known == nullptr)
			{
				continue; // no last-known state to compare; discovery or ProcessDirty will establish it
			}

			ESilentState LiveState = ReadWidgetSilentState(*Pinned);
			if (!VisibleRoots.Contains(FindRoot(*Pinned, RootMemo)))
			{
				LiveState |= ESilentState::Detached;
			}
			if (LiveState != Known->SilentState)
			{
				// Enqueue only: ProcessDirty is the single writer of the flags.
				EnqueueDirty(Widget);
				++Enqueued;
			}
		}

		return Enqueued > 0;
	}

	bool FCache::ReconcileOrphans()
	{
		// Invariant: every stored id is a LiveById key. Structural churn can transiently map two widgets to
		// one id and strand a row whose id is no longer tracked, which PruneDead never sees since it only
		// sweeps LiveById. Deleting untracked ids restores the invariant and removes only true orphans: a
		// colliding id still owned by a live widget stays a LiveById key through the surviving owner.
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::ReconcileOrphans);

		TArray<FWidgetId> AllIds;
		DB.QueryAllIds(AllIds);

		int32 Removed = 0;
		for (const FWidgetId Id : AllIds)
		{
			if (!LiveById.Contains(Id))
			{
				DeleteRow(Id);
				++Removed;
			}
		}

		if (Removed > 0)
		{
			// The rows are gone, so any entry still naming one would gate its widget out of discovery.
			SweepKnown();
			UE_LOGF(LogWidgetFinder, Verbose, "Reconciled %d orphan widget rows", Removed);
		}
		return Removed > 0;
	}

#if WITH_SLATE_DEBUGGING
	bool FCache::DiscoverNewWidgets()
	{
		// GetAllWidgets is the authoritative construction registry, every SWidget adding itself in its ctor.
		// The event hooks only catch widgets that paint or invalidate, so an *arranged* widget going quiet
		// afterwards (a background dock tab, a collapsed section) would be absent until a manual Refresh.
		// Only arranged widgets, never the pooled population, so this re-enqueues no junk each cadence.
		//
		// Inert in a normal build: the registry needs UE_SLATE_WITH_MEMBER_ATTRIBUTE_DEBUGGING=1, which
		// defaults to 0 and gates UE_WITH_SLATE_DEBUG_WIDGETLIST, so GetAllWidgets hands back a static empty
		// array and this returns on the next line. Kept because it costs nothing when compiled out and is the
		// only thing that converges the store to widgets no event ever mentions. Enable the flag to get it.
		const TArray<const SWidget*>& AllWidgets = FSlateDebugging::GetAllWidgets();
		if (AllWidgets.IsEmpty())
		{
			return false;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::DiscoverNewWidgets);

		// Shared across the sweep, keeping the ignore ancestor walk O(1) amortized.
		TMap<const SWidget*, bool> IgnoreMemo;

		int32 EnqueuedCount = 0;
		for (const SWidget* Widget : AllWidgets)
		{
			// Cheapest rejection first: an already-tracked widget, the steady-state majority, is one probe.
			if (Widget == nullptr || FindKnown(Widget) != nullptr)
			{
				continue;
			}

			// Before the costlier IsIgnored walk, so the sweep never re-enqueues the pooled population.
			if (!UE::WidgetFinder::Private::Cache::HasBeenArranged(*Widget))
			{
				continue;
			}

			// Only for a first sighting: ProcessDirty records an ignore marker, so FindKnown above catches
			// every widget a flush has already looked at.
			if (IsIgnored(*Widget, IgnoreMemo))
			{
				continue;
			}

			// No reachability gate, since the store mirrors every live widget. A detached one is added
			// carrying that state and nothing deletes it for being detached, so there is no churn.
			EnqueueDirty(Widget);
			++EnqueuedCount;
		}

		// One-time visibility into the steady-state cost: the walked-but-never-enqueued gap should be
		// bounded, in the hundreds, not pathological.
		static int32 DiscoverLogBudget = 3;
		if (DiscoverLogBudget > 0)
		{
			--DiscoverLogBudget;
			UE_LOGF(LogWidgetFinder, Log,
				"Discovery sweep: registry=%d known=%d enqueued=%d",
				AllWidgets.Num(), KnownIds.Num(), EnqueuedCount);
		}

		return EnqueuedCount > 0;
	}
#endif

	FCache::FChildPosition FCache::FindChildPosition(const SWidget& Parent, const SWidget& Child, FIdentityMemo& Memo)
	{
		FChildPositions* Positions = Memo.PositionsByParent.Find(&Parent);
		if (Positions == nullptr)
		{
			Positions = &Memo.PositionsByParent.Add(&Parent);

			// The reflector-grade child set, so this matches what the prime walk sees.
			if (FChildren* Children = const_cast<SWidget&>(Parent).Debug_GetChildrenForReflector())
			{
				const int32 Num = Children->Num();
				Positions->Reserve(Num);
				TMap<FName, int32> CountByType;
				for (int32 Index = 0; Index < Num; ++Index)
				{
					const SWidget& Sibling = Children->GetChildAt(Index).Get();
					FChildPosition& Position = Positions->Add(&Sibling);
					Position.SiblingIndex = Index;
					Position.Type = Sibling.GetType();
					Position.TypeIndex = CountByType.FindOrAdd(Position.Type)++;
				}
				for (TPair<const SWidget*, FChildPosition>& Pair : *Positions)
				{
					Pair.Value.SameTypeCount = CountByType[Pair.Value.Type];
				}
			}
		}

		const FChildPosition* Found = Positions->Find(&Child);
		return Found != nullptr ? *Found : FChildPosition();
	}

	FCache::FIdentity FCache::ResolveIdentity(const SWidget& Widget, FIdentityMemo& Memo) const
	{
		using namespace Cache;

		if (const FIdentity* Cached = Memo.Identities.Find(&Widget))
		{
			return *Cached;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::ResolveIdentity);

		FIdentity Result;

		const FName TypeName = Widget.GetType();

		const TSharedPtr<SWidget> Parent = Widget.GetParentWidget();
		if (!Parent.IsValid())
		{
			// Root segment: the window title when this is a window, else whatever anchor the widget carries.
			FString AnchorKey;
			FString AnchorValue;
			if (Widget.Advanced_IsWindow())
			{
				const FString Title = static_cast<const SWindow&>(Widget).GetTitle().ToString();
				if (!Title.IsEmpty())
				{
					AnchorKey = TEXT("windowtitle");
					AnchorValue = Title;
				}
			}
			if (AnchorKey.IsEmpty())
			{
				GetBestAnchor(Widget, AnchorKey, AnchorValue);
			}

			Result.Selector = TEXT("/") + UE::WidgetFinder::Private::Identity::ComposeSegment(TypeName.ToString(), AnchorKey, AnchorValue, INDEX_NONE);
			Result.Depth = 0;
			Result.SiblingIndex = 0;
			Result.TypeIndex = 0;
		}
		else
		{
			const FIdentity ParentIdentity = ResolveIdentity(*Parent, Memo);

			const FChildPosition Position = FindChildPosition(*Parent, Widget, Memo);
			Result.TypeIndex = Position.TypeIndex;

			FString AnchorKey;
			FString AnchorValue;
			GetBestAnchor(Widget, AnchorKey, AnchorValue);

			// nthtype only when siblings share this type, type alone being unique otherwise. An anchor, when
			// present, is kept regardless, for readability.
			const int32 NthTypeArg = (Position.SameTypeCount >= 2) ? Result.TypeIndex : INDEX_NONE;
			const FString Segment = UE::WidgetFinder::Private::Identity::ComposeSegment(TypeName.ToString(), AnchorKey, AnchorValue, NthTypeArg);

			Result.Selector = ParentIdentity.Selector + TEXT("/") + Segment;
			Result.ParentId = ParentIdentity.Id;
			Result.Depth = ParentIdentity.Depth + 1;
			Result.SiblingIndex = Position.SiblingIndex;
		}

		Result.Id = UE::WidgetFinder::Private::Identity::HashSelector(Result.Selector);

		Memo.Identities.Add(&Widget, Result);
		return Result;
	}

	void FCache::ExtractRecord(
		const SWidget& Widget,
		const FIdentity& Identity,
		const TSet<const SWidget*>& VisibleRoots,
		TMap<const SWidget*, const SWidget*>& RootMemo,
		FRecord& OutRecord) const
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FCache::ExtractRecord);

		OutRecord.StableId = Identity.Id;
		OutRecord.ParentId = Identity.ParentId;
		OutRecord.Depth = Identity.Depth;
		OutRecord.SiblingIndex = Identity.SiblingIndex;
		OutRecord.TypeIndex = Identity.TypeIndex;
		OutRecord.LastSeenFrame = FlushFrame;

		OutRecord.Type = Widget.GetType().ToString();

		const FString ReflectionName = UE::WidgetFinder::Private::Cache::GetReflectionName(Widget);
		OutRecord.Name = ReflectionName.IsEmpty() ? OutRecord.Type : ReflectionName;

		// The canonical selector path doubles as a readable identity and a valid query.
		OutRecord.Path = Identity.Selector;

		// One memoized walk answers both the window title and `detached`, keeping them consistent by
		// construction. The title comes off the root even when that root is not a *visible* window, so a
		// detached widget stays findable by the window it belongs to.
		const SWidget* Root = FindRoot(Widget, RootMemo);
		if (Root != nullptr && Root->Advanced_IsWindow())
		{
			OutRecord.WindowTitle = static_cast<const SWindow*>(Root)->GetTitle().ToString();
		}

		// State: what the widget is right now. The silent bits come from the same reads the paint hook and the
		// sweep compare against, or they would disagree with this record and re-enqueue the widget forever.
		OutRecord.bVisible = Widget.GetVisibility().IsVisible();
		const ESilentState SilentState = ReadWidgetSilentState(Widget);
		OutRecord.bEnabled = EnumHasAnyFlags(SilentState, ESilentState::Enabled);
		OutRecord.bHovered = EnumHasAnyFlags(SilentState, ESilentState::Hovered);
		OutRecord.bFocused = Widget.HasAnyUserFocus().IsSet();
		// The same root ReconcileSilentState compares against, so the two never disagree. A disagreement
		// would re-enqueue this widget every cadence, forever.
		OutRecord.bDetached = !VisibleRoots.Contains(Root);
		// Capability: what the widget can be. navigable is derived at query time, so it is not stored.
		OutRecord.bFocusable = Widget.SupportsKeyboardFocus();
		OutRecord.bHoverable = Widget.GetVisibility().IsHitTestVisible();
		OutRecord.bHasCustomNav = Widget.GetMetaData<FNavigationMetaData>().IsValid();

		// tag, isa and tooltip are universal meta, from the trait registry's SWidget base extractor, applied
		// by the Apply below.

		const FGeometry& Geometry = Widget.GetCachedGeometry();
		const FVector2f Position = Geometry.GetAbsolutePosition();
		const FVector2f LocalSize = Geometry.GetLocalSize();
		// Absolute size shares Position's render space, both applying the accumulated transform, keeping the
		// position() hit-test rect correct on DPI-scaled monitors. Local size stays, for size().
		const FVector2f AbsoluteSize = Geometry.GetAbsoluteSize();
		OutRecord.PosX = static_cast<float>(Position.X);
		OutRecord.PosY = static_cast<float>(Position.Y);
		OutRecord.SizeX = static_cast<float>(LocalSize.X);
		OutRecord.SizeY = static_cast<float>(LocalSize.Y);
		OutRecord.AbsSizeX = static_cast<float>(AbsoluteSize.X);
		OutRecord.AbsSizeY = static_cast<float>(AbsoluteSize.Y);

		// "<absolute path>:line", Slate storing the compiler's __FILE__, so `src` globs it. NAME_None outside
		// non-shipping builds, where it stays empty and `src` simply never matches.
		const FName Created = Widget.GetCreatedInLocation();
		if (!Created.IsNone())
		{
			OutRecord.SourceLocation = FString::Printf(TEXT("%s:%d"), *Created.GetPlainNameString(), Created.GetNumber());
		}

		FTraitRegistry::Get().Apply(Widget, OutRecord.Meta);
	}

	bool FCache::IsIgnored(const SWidget& Widget, TMap<const SWidget*, bool>& Memo) const
	{
		// Ignored if the widget or any ancestor carries the marker. Ignoring propagates down a subtree, so every
		// widget on the chain shares the outcome and is recorded, stopping at the first one already decided this flush.
		TArray<const SWidget*, TInlineAllocator<32>> Chain;
		bool bIgnored = false;
		for (const SWidget* Current = &Widget; Current != nullptr; Current = Current->GetParentWidget().Get())
		{
			if (const bool* Cached = Memo.Find(Current))
			{
				bIgnored = *Cached;
				break;
			}

			Chain.Add(Current);

			// Every FTagMetaData, not just the first, or ours hides behind another system's tag.
			// GetAllMetaData allocates nothing on the common path, where a widget carries no tag.
			bool bTagged = false;
			for (const TSharedRef<FTagMetaData>& Tag : Current->GetAllMetaData<FTagMetaData>())
			{
				if (Tag->Tag == IgnoreWidgetTreeTag)
				{
					bTagged = true;
					break;
				}
			}
			if (bTagged)
			{
				bIgnored = true;
				break;
			}
		}

		for (const SWidget* Node : Chain)
		{
			Memo.Add(Node, bIgnored);
		}
		return bIgnored;
	}

	TWeakPtr<const SWidget> FCache::ResolveWidget(FWidgetId StableId) const
	{
		if (const TWeakPtr<const SWidget>* Found = LiveById.Find(StableId))
		{
			return *Found;
		}
		return nullptr;
	}

	void FCache::HandleWidgetInvalidated(const FSlateWidgetInvalidatedArgs& Args)
	{
		// The MoviePlayer loading screen paints and invalidates on its own thread, and the cache is game thread only.
		if (!IsInGameThread())
		{
			return;
		}

		// Any invalidation may have moved this widget's metadata or geometry.
		EnqueueDirty(Args.Widget);

		// A reparented child (eg: a docked tab) keeps its pointer and never self-invalidates, so only re-reading
		// the parent's children refreshes its row. Not here though: AssignParentWidget sends this while the slot
		// is still being built, when Num() can count a child GetChildAt() cannot return yet.
		if (Args.Widget 
			&& Args.Widget->DoesSharedInstanceExist() 
			&& EnumHasAnyFlags(Args.WidgetReason, EInvalidateWidgetReason::ChildOrder))
		{
			PendingChildOrder.Add(Args.Widget->AsWeak());
		}
	}

	void FCache::HandleBeginWidgetPaint(const FSlateBeginWidgetPaintArgs& Args)
	{
		// Same as HandleWidgetInvalidated, loading screen paints run off the game thread.
		if (!IsInGameThread())
		{
			return;
		}

		// Paint fires for every visible widget every frame, so it enqueues newly seen widgets: enough to
		// discover what appeared since the last prime, without re-extracting the visible tree each frame.
		// Invalidation aside, this is the only discovery most widgets get, so a widget wrongly read as known
		// here never reaches the store at all. Hence FindKnown, never a bare Contains.
		// A known widget whose enabled or hovered state flipped is re-enqueued too, neither sending an invalidation.
		// Detached is left to the sweep: it needs the root walk, and a painting widget is attached anyway.
		const FKnownWidget* Known = FindKnown(&Args.Widget);
		if (Known == nullptr
			|| (Known->Id.IsValid() && (Known->SilentState & ~ESilentState::Detached) != ReadWidgetSilentState(Args.Widget)))
		{
			EnqueueDirty(&Args.Widget);
		}
	}

	void FCache::HandleFocusChanging(
		const FFocusEvent& /*FocusEvent*/,
		const FWeakWidgetPath& /*OldFocusedWidgetPath*/,
		const TSharedPtr<SWidget>& OldFocusedWidget,
		const FWidgetPath& /*NewFocusedWidgetPath*/,
		const TSharedPtr<SWidget>& NewFocusedWidget)
	{
		// Both endpoints, so the old widget drops `focused` and the new gains it. Either may be null, focus
		// arriving from or leaving to nothing, which EnqueueDirty tolerates.
		EnqueueDirty(OldFocusedWidget.Get());
		EnqueueDirty(NewFocusedWidget.Get());
	}
}
