// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SWFPanel.h"
#include "Containers/Set.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Internationalization.h"
#include "Math/UnrealMathUtility.h"
#include "Service/WFQueryService.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"
#include "Types/ISlateMetaData.h"
#include "UObject/NameTypes.h"
#include "WFCoreBackendRegistry.h"
#include "WFSubsystem.h"
#include "WFTags.h"
#include "Widgets/Documentation/SWFDocumentation.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWFDetails.h"
#include "Widgets/SWFRow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/WFWidgetHelpers.h"

#define LOCTEXT_NAMESPACE "SWFPanel"

namespace UE::WidgetFinder::Private::Widgets
{
	namespace Panel
	{
		/**
		 * Coalesces store-driven list refreshes, since re-querying the whole list at the store's flush rate
		 * dominates the panel's cost. User actions bypass it and rebuild immediately.
		 */
		static TAutoConsoleVariable<float> CVarRefreshThrottleSeconds(
			TEXT("WidgetFinder.Panel.RefreshThrottleSeconds"),
			0.75f,
			TEXT("Minimum seconds between store-driven refreshes of the Widget Finder result list. User actions (typing, Refresh) are not throttled."),
			ECVF_Default);

		/** Debounce time: how long typing must pause before the list re-queries. 0 re-queries on the next tick. */
		static TAutoConsoleVariable<float> CVarSearchDebounceSeconds(
			TEXT("WidgetFinder.Panel.SearchDebounceSeconds"),
			0.15f,
			TEXT("Seconds the Widget Finder search box waits after the last keystroke before re-querying the list."),
			ECVF_Default);

		static double GetRefreshThrottleSeconds()
		{
			return FMath::Max(CVarRefreshThrottleSeconds.GetValueOnGameThread(), 0.0f);
		}

		static double GetSearchDebounceSeconds()
		{
			return FMath::Max(CVarSearchDebounceSeconds.GetValueOnGameThread(), 0.0f);
		}

		/**
		 * Compares the flags a widget can flip while keeping its stable id, deciding whether a selected row's
		 * inspector needs re-pushing on a same-set refresh. Geometry is ignored, its sub-pixel drift being
		 * constant enough that folding it in would only cause flicker.
		 */
		static bool LiveFlagsEqual(const FRecord& A, const FRecord& B)
		{
			return A.bVisible == B.bVisible
				&& A.bEnabled == B.bEnabled
				&& A.bHovered == B.bHovered
				&& A.bFocused == B.bFocused
				&& A.bDetached == B.bDetached
				&& A.bFocusable == B.bFocusable
				&& A.bHoverable == B.bHoverable
				&& A.bHasCustomNav == B.bHasCustomNav;
		}

		/**
		 * Copy fresh values onto a persistent row, in place so the list view, which tracks by object identity,
		 * keeps it selected. Only when a live flag moved, else an unchanged selection would rebuild the
		 * inspector every flush. Fresh may be meta-less, from a query that reads no meta, so what the inspector
		 * already loaded is kept. True when it updated.
		 */
		static bool RefreshRowInPlace(const FRecordPtr& Row, const FRecord& Fresh)
		{
			if (!Row.IsValid() || LiveFlagsEqual(*Row, Fresh))
			{
				return false;
			}

			TArray<TPair<FName, FString>> PreservedMeta = MoveTemp(Row->Meta);
			*Row = Fresh;
			if (Row->Meta.IsEmpty())
			{
				Row->Meta = MoveTemp(PreservedMeta);
			}
			return true;
		}
	}

	SBrowserPanel::SBrowserPanel() = default;

	void SBrowserPanel::Construct(const FArguments& InArgs, const TSharedRef<FQueryService>& InService)
	{
		// Excludes this widget and its descendants from the store, so it never mirrors the panel's own cells
		// back and grows every refresh. Only our namespaced tag is excluded, so other editor content stays
		// captured and the panel stays pickable in the Widget Reflector. Menus open in detached popups
		// outside this subtree and are tagged separately where they are built.
		AddMetadata(MakeShared<FTagMetaData>(IgnoreWidgetTreeTag));

		// The module-owned engine, which also serves agent queries. Store changes refresh the list, throttled
		// in Tick.
		WeakService = InService;
		InService->OnStoreUpdated().AddSP(this, &SBrowserPanel::HandleStoreUpdated);

		QueryRoot = Query::MatchAll();

		// To flush throttled, store-driven list refreshes.
		SetCanTick(true);

		ChildSlot
		[
			SNew(SVerticalBox)

			// Toolbar: service toggle, search box, tree navigation, options menu.
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(4.0f)
			[
				SNew(SHorizontalBox)

				// The store is off until started and stopping empties it. Everything to the right needs an
				// open store, so it all disables while stopped.
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SButton)
					.ToolTip(MakeIgnoredToolTip(TAttribute<FText>(this, &SBrowserPanel::GetServiceButtonTooltip)))
					.OnClicked(this, &SBrowserPanel::HandleToggleServiceClicked)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SImage)
							.Image(this, &SBrowserPanel::GetServiceButtonIcon)
							.ColorAndOpacity(FSlateColor::UseForeground())
						]

						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(this, &SBrowserPanel::GetServiceButtonLabel)
						]
					]
				]

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(SSearchBox)
					.HintText(LOCTEXT("SearchHint", "Search using advanced query syntax..."))
					.OnTextChanged(this, &SBrowserPanel::HandleSearchTextChanged)
				]

				// Moves the single selection to a neighbour.
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SHorizontalBox)

					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						MakeNavigationButton(LOCTEXT("NavParentTip", "Select the parent of the selected widget."), ENeighbourDirection::Parent, TEXT("Icons.ArrowUp"))
					]

					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						MakeNavigationButton(LOCTEXT("NavPrevTip", "Select the previous sibling of the selected widget."), ENeighbourDirection::PrevSibling, TEXT("Icons.ArrowLeft"))
					]

					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						MakeNavigationButton(LOCTEXT("NavNextTip", "Select the next sibling of the selected widget."), ENeighbourDirection::NextSibling, TEXT("Icons.ArrowRight"))
					]

					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						MakeNavigationButton(LOCTEXT("NavChildTip", "Select the first child of the selected widget."), ENeighbourDirection::FirstChild, TEXT("Icons.ArrowDown"))
					]
				]

				// Enabled while stopped: the layout entries are view state, and those needing a store gate
				// themselves.
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SComboButton)
					.OnGetMenuContent(this, &SBrowserPanel::BuildOptionsMenu)
					.ToolTip(MakeIgnoredToolTip(LOCTEXT("OptionsTooltip", "Panel advanced options for UI, backend, store.")))
					// To match the nav buttons beside it: the combo style is built around a label plus chevron
					// and leaves a bare icon cramped, its ContentPadding being zero.
					.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
					.ContentPadding(FMargin(4.0f, 2.0f))
					.HasDownArrow(false)
					.ButtonContent()
					[
						SNew(SImage)
						.Image(FCoreStyle::Get().GetBrush("Icons.Settings"))
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
			]

			// Status line: the result count, or a parse error for malformed search text.
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(8.0f, 0.0f, 8.0f, 4.0f)
			[
				SNew(STextBlock)
				.Text(this, &SBrowserPanel::GetStatusText)
				.ColorAndOpacity(this, &SBrowserPanel::GetStatusColor)
			]

			// Results over the inspector, resizable. The list carries identity columns only, everything else
			// reading better in the detail table than in a cramped cell.
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(ContentSplitter, SSplitter)
				.Orientation(Orient_Vertical)

				+ SSplitter::Slot()
				.Value(0.65f)
				[
					SAssignNew(ListView, SRecordListView)
					.ListItemsSource(&VisibleRows)
					.SelectionMode(ESelectionMode::Multi)
					.OnGenerateRow(this, &SBrowserPanel::HandleGenerateRow)
					.OnSelectionChanged(this, &SBrowserPanel::HandleSelectionChanged)
					.HeaderRow(
						SNew(SHeaderRow)
						+ SHeaderRow::Column(SRow::StableId).DefaultLabel(LOCTEXT("ColStableId", "Stable Id")).FillWidth(0.16f)
						+ SHeaderRow::Column(SRow::Type).DefaultLabel(LOCTEXT("ColType", "Type")).FillWidth(0.22f)
						+ SHeaderRow::Column(SRow::Path).DefaultLabel(LOCTEXT("ColPath", "Selector")).FillWidth(0.62f)
					)
				]

				+ SSplitter::Slot()
				.Value(0.35f)
				[
					SAssignNew(DetailsView, SDetails)
				]
			]
		];

		RebuildVisibleRows();
	}

	SBrowserPanel::~SBrowserPanel()
	{
		// Leave the service running: the module owns it, and it may serve agent queries after the tab closes.
		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (Service)
		{
			Service->OnStoreUpdated().RemoveAll(this);
			Service->ClearHighlight();
		}
	}

	void SBrowserPanel::SwitchBackend(FName NewBackendId)
	{
		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (!Service)
		{
			return;
		}

		// Drop the per-backend view state so the new backend re-materializes cleanly from the live tree, then
		// rebuild immediately, this being a user action.
		RowsById.Reset();
		LastMaterializedIds.Reset();
		Service->SwitchBackend(NewBackendId);
		RebuildVisibleRows();
	}

	TSharedRef<SWidget> SBrowserPanel::BuildOptionsMenu()
	{
		FMenuBuilder MenuBuilder(/*bShouldCloseWindowAfterMenuSelection*/ true, nullptr);

		MenuBuilder.BeginSection(NAME_None, LOCTEXT("OptionsStoreHeading", "Store"));
		MenuBuilder.AddMenuEntry(
			LOCTEXT("RefreshLabel", "Refresh"),
			LOCTEXT("RefreshTooltip", "Re-scan the live widget tree from scratch."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SBrowserPanel::HandleRefresh),
				FCanExecuteAction::CreateSP(this, &SBrowserPanel::IsServiceRunning)));
		MenuBuilder.EndSection();

		// Switching creates a new store and re-scans into it, so these follow the service.
		const FBackendRegistry& BackendRegistry = FBackendRegistry::Get();
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("OptionsBackendHeading", "Storage backend"));
		for (const FName BackendId : BackendRegistry.GetBackendIds())
		{
			MenuBuilder.AddMenuEntry(
				BackendRegistry.GetDisplayName(BackendId),
				LOCTEXT("BackendEntryTooltip", "Switch to this storage backend, re-scanning the live widget tree into it."),
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateSP(this, &SBrowserPanel::SwitchBackend, BackendId),
					FCanExecuteAction::CreateSP(this, &SBrowserPanel::IsServiceRunning),
					FIsActionChecked::CreateSP(this, &SBrowserPanel::IsActiveBackend, BackendId)),
				NAME_None,
				EUserInterfaceActionType::RadioButton);
		}
		MenuBuilder.EndSection();

		MenuBuilder.BeginSection(NAME_None, LOCTEXT("OptionsLayoutHeading", "Panel layout"));
		auto AddLayoutEntry = [this, &MenuBuilder](const FText& Label, const FText& Tooltip, EOrientation InOrientation)
		{
			MenuBuilder.AddMenuEntry(
				Label,
				Tooltip,
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateSP(this, &SBrowserPanel::SetPanelOrientation, InOrientation),
					FCanExecuteAction(),
					FIsActionChecked::CreateSP(this, &SBrowserPanel::IsPanelOrientation, InOrientation)),
				NAME_None,
				EUserInterfaceActionType::RadioButton);
		};
		AddLayoutEntry(
			LOCTEXT("LayoutHorizontalLabel", "Horizontal"),
			LOCTEXT("LayoutHorizontalTooltip", "Show the details beside the result list."),
			Orient_Horizontal);
		AddLayoutEntry(
			LOCTEXT("LayoutVerticalLabel", "Vertical"),
			LOCTEXT("LayoutVerticalTooltip", "Show the details below the result list."),
			Orient_Vertical);
		MenuBuilder.EndSection();

		// Unguarded, unlike the entries above: the reference comes from the static term registry.
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("OptionsHelpHeading", "Help"));
		MenuBuilder.AddMenuEntry(
			LOCTEXT("DocumentationLabel", "Documentation"),
			LOCTEXT("DocumentationTooltip", "Open the query syntax reference: every search term, by category."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateStatic(&SDocumentation::Open)));
		MenuBuilder.EndSection();

		// A detached popup, outside the panel subtree, so it needs its own tag or the cache mirrors its
		// entries. Sub-menu fly-outs are separate popups and stay uncovered, existing only while open.
		TSharedRef<SWidget> Menu = MenuBuilder.MakeWidget();
		Menu->AddMetadata(MakeShared<FTagMetaData>(IgnoreWidgetTreeTag));
		return Menu;
	}

	void SBrowserPanel::SetPanelOrientation(EOrientation NewOrientation)
	{
		if (ContentSplitter.IsValid())
		{
			ContentSplitter->SetOrientation(NewOrientation);
		}
	}

	bool SBrowserPanel::IsPanelOrientation(EOrientation InOrientation) const
	{
		return ContentSplitter.IsValid() && ContentSplitter->GetOrientation() == InOrientation;
	}

	bool SBrowserPanel::IsActiveBackend(FName BackendId) const
	{
		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		return Service && BackendId == Service->GetActiveBackendId();
	}

	void SBrowserPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
	{
		SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

		// A settled search is the user's own action, so it skips the store throttle below.
		if (bSearchRebuildPending && InCurrentTime >= SearchRebuildDueTime)
		{
			LastListRebuildTime = InCurrentTime;
			RebuildVisibleRows();
			return;
		}

		// At most once per throttle interval, coalescing bursts into one rebuild. Tick does not run while the
		// tab is hidden, so nothing rebuilds until it is shown again.
		if (bListRefreshPending && (InCurrentTime - LastListRebuildTime) >= Panel::GetRefreshThrottleSeconds())
		{
			LastListRebuildTime = InCurrentTime;
			RebuildVisibleRows();
		}
	}

	void SBrowserPanel::RebuildVisibleRows()
	{
		// Either pending rebuild is satisfied by this one.
		bListRefreshPending = false;
		bSearchRebuildPending = false;

		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (!Service || !Service->GetStore())
		{
			// No store, the service being stopped or no backend having opened. Dropping the view state lets a
			// later start re-materialize from scratch, and stops the inspector showing a row that is gone.
			VisibleRows.Reset();
			LastMaterializedIds.Reset();
			RowsById.Reset();
			SelectedWidgets.Reset();
			if (ListView.IsValid())
			{
				ListView->ClearSelection();
				ListView->RequestListRefresh();
			}
			UpdateDetailsForSelection();
			return;
		}

		const bool bApplyTextFilter = QueryRoot.IsValid() && !Query::IsMatchAll(QueryRoot);

		// With no text query the visible set is exactly the store's contents, so re-querying just the ids and
		// bailing when unchanged skips materializing thousands of records, and a refresh that would hitch an
		// in-progress scroll.
		if (!bApplyTextFilter)
		{
			TArray<FWidgetId> StoreIds;
			Service->QueryOrderedIds(StoreIds);
			if (StoreIds == LastMaterializedIds)
			{
				// Same rows, so the list is left alone. A selected widget's live state may still have moved
				// under its stable id, so re-read just those rows, as the text-query bail does from its result.
				RefreshSelectedRowsFromStore();
				return;
			}
		}

		// Into the final, ordered match list, the service owning the whole-tree relationship graph. These
		// candidate instances only compute the result; the commit step below updates the persistent objects
		// the list holds. The panel shows every match, unpaged.
		FQueryExec Exec;
		FQueryResult Result;
		Service->RunQuery(QueryRoot, Exec, Result);
		TArray<FRecordPtr>& Matched = Result.Matched;

		// The id-sequence the list would now show. Unchanged, it bails without disturbing rows, scroll or
		// selection, which is safe because the listed identity columns are stable while a row's id is, and
		// the detail pane loads the unlisted fields on selection.
		TArray<FWidgetId> NewIds;
		NewIds.Reserve(Matched.Num());
		for (const FRecordPtr& Row : Matched)
		{
			NewIds.Add(Row->StableId);
		}
		if (NewIds == LastMaterializedIds)
		{
			// Same rows in the same order, so the list view is left untouched. A selected widget's live state
			// may still have moved under a stable id, `detached` flipping as a tooltip shows say, so refresh
			// just those rows in place and the detail pane keeps tracking them.
			RefreshSelectedRowsInPlace(Matched);
			return;
		}

		// The result changed. Committing through persistent record objects keyed by stable id is what lets
		// the list view's selection, tracked by item identity, survive the refresh.
		VisibleRows.Reset();
		VisibleRows.Reserve(Matched.Num());

		TSet<FWidgetId> SeenIds;
		SeenIds.Reserve(Matched.Num());

		for (const FRecordPtr& Candidate : Matched)
		{
			FRecordPtr& Persistent = RowsById.FindOrAdd(Candidate->StableId);
			if (Persistent.IsValid())
			{
				*Persistent = *Candidate; // in place, keeping the instance
			}
			else
			{
				// A copy: the service patches its own instance in place on every flush.
				Persistent = MakeShared<FRecord>(*Candidate);
			}

			SeenIds.Add(Candidate->StableId);
			VisibleRows.Add(Persistent);
		}

		// Drop the persistent objects no longer visible.
		for (TMap<FWidgetId, FRecordPtr>::TIterator It(RowsById); It; ++It)
		{
			if (!SeenIds.Contains(It.Key()))
			{
				It.RemoveCurrent();
			}
		}

		if (ListView.IsValid())
		{
			ListView->RequestListRefresh();
		}

		// Re-apply the selection to whatever rows now resolve to the previously selected widgets, remembered
		// weakly in HandleSelectionChanged, so it survives a widget's id changing on detach. Resolving the
		// *new* rows' ids works because those are current, the old ones being gone. Suppressed from
		// HandleSelectionChanged, the highlight already tracking these widgets weakly.
		TSet<const SWidget*> PrevSelectedWidgets;
		for (const TWeakPtr<const SWidget>& WeakWidget : SelectedWidgets)
		{
			if (const TSharedPtr<const SWidget> Widget = WeakWidget.Pin())
			{
				PrevSelectedWidgets.Add(Widget.Get());
			}
		}

		if (!PrevSelectedWidgets.IsEmpty() && ListView.IsValid())
		{
			TArray<FRecordPtr> ToSelect;
			for (const FRecordPtr& Row : VisibleRows)
			{
				if (const TSharedPtr<const SWidget> Widget = Service->ResolveWidget(Row->StableId).Pin())
				{
					if (PrevSelectedWidgets.Contains(Widget.Get()))
					{
						ToSelect.Add(Row);
					}
				}
			}

			bRestoringSelection = true;
			ListView->ClearSelection();
			if (!ToSelect.IsEmpty())
			{
				ListView->SetItemSelection(ToSelect, true, ESelectInfo::Direct);
			}
			bRestoringSelection = false;
		}

		// So the next rebuild, fast path or full compare, can detect that nothing changed.
		LastMaterializedIds = MoveTemp(NewIds);

		// So the inspector reflects the values just committed: it snapshotted the selected row, and cannot
		// otherwise see that the record was updated in place or re-identified above. Only a *structural*
		// change or a user action reaches here, the constant attribute churn bailing at the id-sequence
		// check, so this does not reintroduce the old per-flush flicker.
		UpdateDetailsForSelection();
	}

	void SBrowserPanel::HandleSearchTextChanged(const FText& NewText)
	{
		// The service collects the resulting relationship nodes and builds the graph as needed. The captured
		// error lets the status line say *why* a query was rejected.
		// A rejected query shows nothing rather than everything, so a typo cannot pass for "matches all".
		TValueOrError<FQueryNodePtr, FText> Parsed = Query::Parse(NewText.ToString());
		bQueryParseError = Parsed.HasError();
		QueryParseError = bQueryParseError ? Parsed.StealError() : FText::GetEmpty();
		QueryRoot = bQueryParseError ? Query::MatchNone() : Parsed.StealValue();

		// Debounced: every keystroke pushes the due time back, so Tick re-queries once the typing pauses.
		bSearchRebuildPending = true;
		SearchRebuildDueTime = FSlateApplication::Get().GetCurrentTime() + Panel::GetSearchDebounceSeconds();
	}

	TSharedRef<SWidget> SBrowserPanel::MakeNavigationButton(const FText& ToolTip, ENeighbourDirection Direction, FName IconName)
	{
		// Core-style arrows, so they resolve under -game.
		return SNew(SButton)
			.ToolTip(MakeIgnoredToolTip(ToolTip))
			.IsEnabled(this, &SBrowserPanel::CanNavigate)
			.OnClicked(FOnClicked::CreateSP(this, &SBrowserPanel::HandleNavigate, Direction))
			[
				SNew(SImage)
				.Image(FCoreStyle::Get().GetBrush(IconName))
				.ColorAndOpacity(FSlateColor::UseForeground())
			];
	}

	FReply SBrowserPanel::HandleToggleServiceClicked()
	{
		if (UWidgetFinderSubsystem* Subsystem = UWidgetFinderSubsystem::Get())
		{
			if (Subsystem->IsServiceRunning())
			{
				Subsystem->StopService();
			}
			else
			{
				Subsystem->StartService();
			}
		}

		// Now, not on the throttled flush: this is a user action.
		RebuildVisibleRows();
		return FReply::Handled();
	}

	bool SBrowserPanel::IsServiceRunning() const
	{
		const UWidgetFinderSubsystem* Subsystem = UWidgetFinderSubsystem::Get();
		return Subsystem != nullptr && Subsystem->IsServiceRunning();
	}

	FText SBrowserPanel::GetServiceButtonLabel() const
	{
		return IsServiceRunning() ? LOCTEXT("StopServiceLabel", "Stop") : LOCTEXT("StartServiceLabel", "Start");
	}

	const FSlateBrush* SBrowserPanel::GetServiceButtonIcon() const
	{
		static const FLazyName PlayIcon = "Icons.Toolbar.Play";
		static const FLazyName StopIcon = "Icons.Toolbar.Stop";

		// Optional, not required: these icons live in the editor style, while the panel also runs under -game
		// and in a packaged build, where only the core style exists. A missing brush then resolves to a
		// zero-size no-op, leaving a text-only button rather than the missing-image checkerboard.
		return FAppStyle::Get().GetOptionalBrush(IsServiceRunning() ? StopIcon : PlayIcon);
	}

	FText SBrowserPanel::GetServiceButtonTooltip() const
	{
		return IsServiceRunning()
			? LOCTEXT("StopServiceTooltip", "Stop mirroring the live widget tree and empty the store. Queries fail until it is started again.")
			: LOCTEXT("StartServiceTooltip", "Start mirroring the live widget tree into the store (off by default). Scans everything once, then keeps up as the UI changes.");
	}

	FText SBrowserPanel::GetStatusText() const
	{
		// The store is off by default, so an empty list must read as not started, not as nothing matched.
		if (!IsServiceRunning())
		{
			return LOCTEXT("StatusServiceStopped", "Service stopped - press Start to scan the live widget tree");
		}

		if (bQueryParseError)
		{
			// A parse failure matches nothing and blanks the list, which would otherwise look like a valid
			// zero-result query.
			return QueryParseError.IsEmpty()
				? LOCTEXT("StatusParseError", "Couldn't parse query - no results shown")
				: FText::Format(LOCTEXT("StatusParseErrorReason", "{0} - no results shown"), QueryParseError);
		}

		return FText::Format(
			LOCTEXT("StatusResultCount", "{0} {0}|plural(one=result,other=results)"),
			VisibleRows.Num());
	}

	FSlateColor SBrowserPanel::GetStatusColor() const
	{
		// A stopped service is a state, not a problem, so it stays subdued even with malformed search text:
		// the parse error is not what the line reports then.
		return (bQueryParseError && IsServiceRunning()) ? FStyleColors::Warning : FSlateColor::UseSubduedForeground();
	}

	void SBrowserPanel::HandleRefresh()
	{
		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (Service)
		{
			Service->RequestReprime();
		}
	}

	void SBrowserPanel::HandleStoreUpdated(bool bStructuralChange)
	{
		// Skip the attribute-only churn the editor produces constantly, since the list columns and a
		// structure-only filter change only on a structural update. A text query can match on attributes, so
		// it refreshes too. This only marks pending, Tick flushing on a throttled cadence.
		const bool bQueryActive = QueryRoot.IsValid() && !Query::IsMatchAll(QueryRoot);
		if (bStructuralChange || bQueryActive)
		{
			bListRefreshPending = true;
		}
	}

	TSharedRef<ITableRow> SBrowserPanel::HandleGenerateRow(FRecordPtr Item, const TSharedRef<STableViewBase>& OwnerTable)
	{
		return SNew(SRow, OwnerTable)
			.Record(Item);
	}

	void SBrowserPanel::HandleSelectionChanged(FRecordPtr /*Item*/, ESelectInfo::Type /*SelectInfo*/)
	{
		// Programmatic churn while RebuildVisibleRows re-applies a selection across an id change. The
		// highlight and details already reflect these widgets.
		if (bRestoringSelection)
		{
			return;
		}

		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (!Service || !ListView.IsValid())
		{
			return;
		}

		// Row objects persist across refreshes, so the list keeps its multi-selection on its own and this
		// fires only for genuine user changes.
		const TArray<FRecordPtr> SelectedRows = ListView->GetSelectedItems();

		TArray<TWeakPtr<const SWidget>> Selected;
		for (const FRecordPtr& Row : SelectedRows)
		{
			if (Row.IsValid())
			{
				Selected.Add(Service->ResolveWidget(Row->StableId));
			}
		}

		// So a later rebuild can re-select by widget even where the row ids changed. Captured at
		// genuine-selection time, because by rebuild time the old id is gone from the store and no longer
		// resolves to a widget.
		SelectedWidgets = Selected;

		Service->SetHighlight(Selected);

		UpdateDetailsForSelection();
	}

	void SBrowserPanel::UpdateDetailsForSelection()
	{
		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (!Service || !ListView.IsValid() || !DetailsView.IsValid())
		{
			return;
		}

		TArray<FRecordPtr> SelectedRows = ListView->GetSelectedItems();

		// The list view holds its selection in a set, so that array's order follows hash layout and permutes
		// whenever a rebuild re-applies the selection. The inspector's picker lists these, so put them back in
		// the order they appear on screen. Only worth a pass over the list when the picker is shown at all.
		if (SelectedRows.Num() > 1)
		{
			const TSet<FRecordPtr> Selected(SelectedRows);
			SelectedRows.Reset();
			for (const FRecordPtr& Row : VisibleRows)
			{
				if (Selected.Contains(Row))
				{
					SelectedRows.Add(Row);
				}
			}
		}

		// The list may have been built without meta, which is skipped when there is no text query, and a
		// rebuild's in-place update overwrites a row with the fresh, often meta-less, result. Every record
		// has at least `isa` meta, so an empty map means not loaded.
		for (const FRecordPtr& Row : SelectedRows)
		{
			if (Row.IsValid() && Row->Meta.IsEmpty())
			{
				Service->LoadMetaInto(*Row);
			}
		}

		DetailsView->SetSelection(SelectedRows);
	}

	void SBrowserPanel::RefreshSelectedRowsInPlace(const TArray<FRecordPtr>& Matched)
	{
		if (!ListView.IsValid())
		{
			return;
		}

		const TArray<FRecordPtr> SelectedRows = ListView->GetSelectedItems();
		if (SelectedRows.IsEmpty())
		{
			return;
		}

		// Indexing the few selected rows, then one pass over the result, avoids indexing the whole
		// possibly-thousands-strong match set on every throttled flush while a row is selected.
		TMap<FWidgetId, FRecordPtr> SelectedById;
		SelectedById.Reserve(SelectedRows.Num());
		for (const FRecordPtr& Row : SelectedRows)
		{
			if (Row.IsValid())
			{
				SelectedById.Add(Row->StableId, Row);
			}
		}

		bool bAnyUpdated = false;
		for (const FRecordPtr& Candidate : Matched)
		{
			if (!Candidate.IsValid())
			{
				continue;
			}
			const FRecordPtr* RowPtr = SelectedById.Find(Candidate->StableId);
			if (RowPtr == nullptr || !RowPtr->IsValid())
			{
				continue;
			}
			bAnyUpdated |= Panel::RefreshRowInPlace(*RowPtr, *Candidate);
		}

		if (bAnyUpdated)
		{
			UpdateDetailsForSelection();
		}
	}

	void SBrowserPanel::RefreshSelectedRowsFromStore()
	{
		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (!Service || !ListView.IsValid())
		{
			return;
		}

		// One row read per selected widget, which is why this can run on the path that deliberately never
		// materializes the store: the cost follows the selection, not the row count.
		bool bAnyUpdated = false;
		for (const FRecordPtr& Row : ListView->GetSelectedItems())
		{
			FRecord Fresh;
			if (Row.IsValid() && Service->QueryRow(Row->StableId, Fresh, /*bLoadMeta=*/ false))
			{
				bAnyUpdated |= Panel::RefreshRowInPlace(Row, Fresh);
			}
		}

		if (bAnyUpdated)
		{
			UpdateDetailsForSelection();
		}
	}

	bool SBrowserPanel::CanNavigate() const
	{
		return ListView.IsValid() && ListView->GetNumItemsSelected() == 1;
	}

	FReply SBrowserPanel::HandleNavigate(ENeighbourDirection Direction)
	{
		const TSharedPtr<FQueryService> Service = WeakService.Pin();
		if (!ListView.IsValid() || !Service)
		{
			return FReply::Handled();
		}

		const TArray<FRecordPtr> Selected = ListView->GetSelectedItems();
		if (Selected.Num() != 1 || !Selected[0].IsValid())
		{
			return FReply::Handled();
		}

		// The service brings the whole-tree graph up to date before resolving the neighbour.
		const FWidgetId TargetId = Service->GetNeighbourId(Selected[0]->StableId, Direction);

		// The neighbour may be filtered out of the list, and only a shown row can be selected.
		if (const FRecordPtr* Target = RowsById.Find(TargetId))
		{
			if (Target->IsValid())
			{
				// Not Direct, so the selection-changed delegate fires and the highlight follows.
				ListView->SetSelection(*Target, ESelectInfo::OnMouseClick);
				ListView->RequestScrollIntoView(*Target);
			}
		}
		return FReply::Handled();
	}
}

#undef LOCTEXT_NAMESPACE
