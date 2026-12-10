// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Input/Reply.h"
#include "Internationalization/Text.h"
#include "Query/WFQuery.h"
#include "Styling/SlateColor.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "UObject/NameTypes.h"
#include "WFCoreRecord.h"
#include "WFCoreTypes.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class ITableRow;
class SSplitter;
class STableViewBase;
struct FSlateBrush;

namespace UE::WidgetFinder::Private
{
	class FQueryService;
	enum class ENeighbourDirection : uint8;
}

namespace UE::WidgetFinder::Private::Widgets
{
	class SDetails;

	/**
	 * Content of the browser: a Start/Stop toggle, a search box, tree navigation, an options menu and a record list.
	 * Hosted in an editor dock tab, or at runtime in a standalone window (see UWidgetFinderSubsystem::CreatePanel).
	 *
	 * The service is off by default, so the panel opens empty with its store controls disabled until it starts.
	 * A pure view over the subsystem-owned FQueryService, holding only view state.
	 * Closing it clears the highlight but leaves the service running for agent queries.
	 */
	class SBrowserPanel : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SBrowserPanel) {}
		SLATE_END_ARGS()

		// Out-of-line: the destructor calls into the forward-declared service to unsubscribe and clear.
		SBrowserPanel();
		virtual ~SBrowserPanel() override;

		/** InService is the module-owned engine this panel views. A dock tab can outlive it past module shutdown. */
		void Construct(const FArguments& InArgs, const TSharedRef<FQueryService>& InService);

		//~ SWidget
		virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	private:
		using SRecordListView = SListView<FRecordPtr>;

		/** Re-run the search query against the store, then refresh the list. */
		void RebuildVisibleRows();

		void HandleSearchTextChanged(const FText& NewText);
		void HandleRefresh();
		void HandleStoreUpdated(bool bStructuralChange);

		/** Start or stop the shared service, then rebuild immediately for feedback. */
		FReply HandleToggleServiceClicked();

		/** True while the shared service is mirroring; gates every control that needs an open store. */
		bool IsServiceRunning() const;

		FText GetServiceButtonLabel() const;
		FText GetServiceButtonTooltip() const;

		/** Play or stop glyph for the toggle. Null outside the editor, where those icons do not exist. */
		const FSlateBrush* GetServiceButtonIcon() const;

		/** Status line under the search box: result count, or a parse error for a malformed query. */
		FText GetStatusText() const;
		FSlateColor GetStatusColor() const;

		/** Switch the shared service to another registered backend, then re-materialize the list. */
		void SwitchBackend(FName NewBackendId);

		bool IsActiveBackend(FName BackendId) const;

		TSharedRef<SWidget> BuildOptionsMenu();

		/** Lays the result list and detail inspector side by side, or stacked. */
		void SetPanelOrientation(EOrientation NewOrientation);
		bool IsPanelOrientation(EOrientation InOrientation) const;

		/** Move the selection to the selected row's parent, sibling or child neighbour. */
		FReply HandleNavigate(ENeighbourDirection Direction);

		/** One toolbar arrow button: the four differ only in tooltip, direction and icon. */
		TSharedRef<SWidget> MakeNavigationButton(const FText& ToolTip, ENeighbourDirection Direction, FName IconName);

		/** Navigation needs exactly one row selected. */
		bool CanNavigate() const;

		TSharedRef<ITableRow> HandleGenerateRow(FRecordPtr Item, const TSharedRef<STableViewBase>& OwnerTable);
		void HandleSelectionChanged(FRecordPtr Item, ESelectInfo::Type SelectInfo);

		/**
		 * Re-push the current selection into the detail inspector, loading meta on demand, so it shows the
		 * latest stored values. Shared by genuine selection changes and post-rebuild refreshes.
		 */
		void UpdateDetailsForSelection();

		/**
		 * Copy fresh field values onto the selected persistent rows, then refresh the inspector. For when the
		 * match set is unchanged, so the list needs no rebuild, but a selected widget's live state may have
		 * moved. Scoped to the selection, avoiding the whole-list copy the id-sequence early-out skips.
		 */
		void RefreshSelectedRowsInPlace(const TArray<FRecordPtr>& Matched);

		/**
		 * The same refresh, reading each selected row straight from the store. For the no-query bail, which
		 * has no result set in hand and deliberately never materializes one.
		 */
		void RefreshSelectedRowsFromStore();

		/** The shared query engine, owned by UWidgetFinderSubsystem. Weak, since a dock tab can outlive it. */
		TWeakPtr<FQueryService> WeakService;

		TArray<FRecordPtr> VisibleRows;
		TSharedPtr<SRecordListView> ListView;

		/** Detail inspector for the selected rows, kept in sync from HandleSelectionChanged. */
		TSharedPtr<SDetails> DetailsView;

		/** Holds the list and the inspector, so its orientation is the panel layout. */
		TSharedPtr<SSplitter> ContentSplitter;

		/**
		 * Persistent row objects updated in place each refresh, so the list view, which tracks selection by
		 * item identity, keeps its selection instead of dropping it every time.
		 */
		TMap<FWidgetId, FRecordPtr> RowsById;

		/** The parsed search query. Never null: an empty box is MatchAll, a malformed one MatchNone. */
		FQueryNodePtr QueryRoot;

		/**
		 * A store update asked for a list refresh. Tick flushes it on a throttled cadence, keeping the heavy
		 * re-query off every flush; user actions rebuild immediately instead.
		 */
		bool bListRefreshPending = false;

		/** Slate time of the last list rebuild, for throttling store-driven refreshes. */
		double LastListRebuildTime = 0.0;

		/**
		 * Typing schedules a rebuild for when the text settles rather than running one per keystroke.
		 * The parse still runs per keystroke, being cheap and what the status line reports.
		 */
		bool bSearchRebuildPending = false;
		double SearchRebuildDueTime = 0.0;

		/**
		 * The ordered ids on display. A filter-only refresh re-queries the matching ids and, when they match
		 * these, skips the rebuild so an in-progress scroll is not disturbed.
		 */
		TArray<FWidgetId> LastMaterializedIds;

		/** True when the current search text failed to parse, which drives the status line. */
		bool bQueryParseError = false;

		/** Why it failed: the offending validator's message. */
		FText QueryParseError;

		/**
		 * Set while RebuildVisibleRows re-applies the prior selection, so HandleSelectionChanged ignores the
		 * programmatic churn. The highlight already tracks the widgets and needs no recompute.
		 */
		bool bRestoringSelection = false;

		/**
		 * The selected live widgets, remembered weakly rather than by row id. A rebuild re-selects the rows
		 * resolving to these, so a selection survives its widget's stable id changing (on detach, say), by
		 * which point the old id's row is gone and could not be recovered from the id.
		 */
		TArray<TWeakPtr<const SWidget>> SelectedWidgets;
	};
}
