// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasBoardBrowser.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardServerContainer.h"
#include "UnrealCanvasFaceLayout.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasResultCache.h"
#include "Styling/AppStyle.h"
#include "Widgets/UnrealCanvasPanelRows.h"
#include "Widgets/SUnrealCanvasDetailsPanel.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SUnrealCanvasGraphView.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasBoardBrowser"

namespace
{
	/** Unreal Canvas's canvas mtimes are Unix milliseconds; FDateTime wants seconds. */
	FText FormatUpdatedAt(const TOptional<uint64>& UpdatedAtMs)
	{
		if (!UpdatedAtMs.IsSet())
		{
			// Never render an unreadable mtime as a date -- see FUnrealCanvasBoardListItem.
			return LOCTEXT("UnknownTime", "unknown");
		}

		const FDateTime Utc = FDateTime::FromUnixTimestamp(static_cast<int64>(UpdatedAtMs.GetValue() / 1000));
		return FText::AsDateTime(Utc, EDateTimeStyle::Short, EDateTimeStyle::Short, FText::GetInvariantTimeZone());
	}
}

TArray<TWeakPtr<SUnrealCanvasBoardBrowser>> SUnrealCanvasBoardBrowser::LiveBrowsers;

/**
 * Open a canvas by id, without the browser list.
 *
 * Two things needed this and neither is a nicety.
 *
 * The first is the harness's restore path. `docGuard` (scripts/slate-drive/check-kit.mjs) PUTs a
 * canvas back behind the editor's back and then tells the editor to reread it, because the editor is
 * holding its own copy and is one node move away from writing the damaged version out again. It has
 * been calling `UnrealCanvas.Canvas.Open` since it was written; that command did not exist, and the call
 * site swallows the failure, so every destructive gate has been relying on a reopen that never
 * happened. That is the harness-reports-success-it-has-not-earned class again, one layer out.
 *
 * The second is reach. The server lists 122 of the 283 documents in the storage root -- child
 * canvases are never listed -- so a gate that needs a fixture the browser cannot show has had no way
 * to get there except by navigating a subgraph that happens to point at it. Resolving by prefix
 * against the list first and falling back to a bare id means both cases go through one command.
 */
static FAutoConsoleCommand GUnrealCanvasOpenCanvasCommand(
	TEXT("UnrealCanvas.Canvas.Open"),
	TEXT("Open a canvas by id: UnrealCanvas.Canvas.Open <idPrefix>. Resolves against the browser's list when\n")
	TEXT("it can, and opens an unlisted id (a child canvas, say) verbatim when it cannot."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&SUnrealCanvasBoardBrowser::OpenFromConsole));

void SUnrealCanvasBoardBrowser::OpenFromConsole(const TArray<FString>& Args)
{
	// Swept here for the same reason SUnrealCanvasGraphView sweeps its own list: a stale weak entry is
	// otherwise indistinguishable from a closed tab.
	LiveBrowsers.RemoveAll([](const TWeakPtr<SUnrealCanvasBoardBrowser>& Weak) { return !Weak.IsValid(); });

	if (Args.Num() != 1 || Args[0].IsEmpty())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Canvas.Open: expected one canvas id prefix.");
		return;
	}

	const TSharedPtr<SUnrealCanvasBoardBrowser> Browser = LiveBrowsers.Num() ? LiveBrowsers.Last().Pin() : nullptr;
	if (!Browser.IsValid())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Canvas.Open: no Unreal Canvas canvas browser is open.");
		return;
	}

	const FString& Prefix = Args[0];
	FCanvasPtr Match;
	for (const FCanvasPtr& Candidate : Browser->AllCanvases)
	{
		if (Candidate.IsValid() && Candidate->CanvasId.StartsWith(Prefix))
		{
			// Ambiguity is refused rather than resolved by list order: two canvases sharing a prefix
			// means the caller does not yet know which one it is testing.
			if (Match.IsValid())
			{
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
					"UnrealCanvas.Canvas.Open: '%ls' matches more than one listed canvas.", *Prefix);
				return;
			}
			Match = Candidate;
		}
	}

	if (!Match.IsValid())
	{
		// Unlisted. Taken verbatim -- a prefix cannot be completed against a list that does not carry
		// it, and inventing the rest of a uuid would open the wrong document rather than fail.
		Match = MakeShared<FUnrealCanvasBoardListItem>();
		Match->CanvasId = Prefix;
		Match->Name = Prefix;
		UE_LOGF(LogUnrealCanvasGraphEditor, Log,
			"UnrealCanvas.Canvas.Open: '%ls' is not in the browser's list; opening it as a literal id.", *Prefix);
	}

	// Cleared, not set. Opening from the console leaves the list view still highlighting whatever was
	// opened last, and SListView only raises a selection change when the selection *changes* -- so
	// clicking the previously-open row afterwards is a no-op and the canvas cannot be reopened by
	// hand. (Found by a gate that opened an unlisted canvas and then could not get back.) Clearing
	// raises a null selection, which `OnCanvasSelected` already ignores, and makes the next click on
	// any row a genuine change.
	if (Browser->CanvasListView.IsValid())
	{
		Browser->CanvasListView->ClearSelection();
	}

	Browser->OpenCanvas(Match);
}

void SUnrealCanvasBoardBrowser::Construct(const FArguments& InArgs)
{
	LiveBrowsers.Add(SharedThis(this));

	StatusText = LOCTEXT("Connecting", "Connecting to the server…");
	SummaryStorageRoots = LOCTEXT("StorageResolving", "resolving…");

	ChildSlot
	[
		SNew(SVerticalBox)

		// ── Toolbar ──────────────────────────────────────────────────────────
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("Refresh", "Refresh"))
				.ToolTipText(LOCTEXT("RefreshTip", "Re-read the canvas list from the server."))
				.OnClicked_Lambda([this]() { RefreshCanvasList(); return FReply::Handled(); })
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.RefreshButton")))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				// The server URL is on screen because "which server am I looking at?" is the first
				// question when two dev instances are running on different ports.
				SNew(STextBlock)
				.Text_Lambda([]() { return FText::FromString(FUnrealCanvasServerClient::Get().GetBaseUrl()); })
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ServerUrl")))
			]
		]

		// ── List | summary ───────────────────────────────────────────────────
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SNew(SSplitter)
			+ SSplitter::Slot()
			.Value(0.26f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.f)
				[
					SAssignNew(FilterBox, SSearchBox)
					.HintText(LOCTEXT("FilterHint", "Filter canvases"))
					.OnTextChanged(this, &SUnrealCanvasBoardBrowser::OnFilterChanged)
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.CanvasFilter")))
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.CanvasList")))
					[
						SAssignNew(CanvasListView, SListView<FCanvasPtr>)
						.ListItemsSource(&VisibleCanvases)
						.OnGenerateRow(this, &SUnrealCanvasBoardBrowser::MakeCanvasRow)
						.OnSelectionChanged(this, &SUnrealCanvasBoardBrowser::OnCanvasSelected)
						// Clicking the row that is ALREADY selected fires no selection change, so
						// without this there is no gesture at all for "read that canvas again" -- and
						// this editor is the second client of a document the web UI can edit while it
						// is open. See OnCanvasClicked.
						.OnMouseButtonClick(this, &SUnrealCanvasBoardBrowser::OnCanvasClicked)
						.SelectionMode(ESelectionMode::Single)
					]
				]
			]
			+ SSplitter::Slot()
			.Value(0.52f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Vertical)

				// The summary stays visible above the graph rather than being replaced by it. It is
				// the only place that says what the graph could NOT draw, and a number you have to
				// go looking for is a number nobody looks at.
				+ SSplitter::Slot()
				.Value(0.28f)
				[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
				.Padding(8.f)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.CanvasSummary")))
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumName", "Canvas"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryName; }),
								TEXT("UnrealCanvas.Summary.Name"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumId", "Id"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryCanvasId; }),
								TEXT("UnrealCanvas.Summary.CanvasId"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumNodes", "Nodes"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryNodeCount; }),
								TEXT("UnrealCanvas.Summary.NodeCount"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumEdges", "Edges"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryEdgeCount; }),
								TEXT("UnrealCanvas.Summary.EdgeCount"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumUnknown", "Unknown kinds"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryUnknownKinds; }),
								TEXT("UnrealCanvas.Summary.UnknownKinds"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumRendered", "Rendered"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryRendered; }),
								TEXT("UnrealCanvas.Summary.Rendered"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumFaces", "Faces"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryFaces; }),
								TEXT("UnrealCanvas.Summary.Faces"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumStorage", "Storage"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryStorageRoots; }),
								TEXT("UnrealCanvas.Summary.StorageRoots"))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f)
						[
							UnrealCanvasPanelRows::LabelValue(LOCTEXT("SumKinds", "Kinds"),
								TAttribute<FText>::CreateLambda([this]() { return SummaryKindHistogram; }),
								TEXT("UnrealCanvas.Summary.Kinds"))
						]
					]
				]
				]

				+ SSplitter::Slot()
				.Value(0.72f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					[
						SAssignNew(GraphView, SUnrealCanvasGraphView)
						.OnCanvasShown(FOnUnrealCanvasBoardShown::CreateSP(this, &SUnrealCanvasBoardBrowser::SummariseShownCanvas))
						.OnNodeSelected(FOnUnrealCanvasNodeSelected::CreateSP(this, &SUnrealCanvasBoardBrowser::ShowNodeDetails))
					]
				]
			]

			// A sibling of the graph, not an overlay on it: what a node IS and where it sits are read
			// together, and a panel that covered the graph would hide the wiring half of it describes.
			+ SSplitter::Slot()
			.Value(0.22f)
			[
				SAssignNew(DetailsPanel, SUnrealCanvasDetailsPanel)
			]
		]

		// ── Status ───────────────────────────────────────────────────────────
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f)
		[
			// Server failures land here verbatim: an unreachable server names itself and says what
			// to do about it, which is the whole point of keeping that error class separate.
			SNew(STextBlock)
			.Text_Lambda([this]() { return StatusText; })
			.AutoWrapText(true)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Status")))
		]
	];

	FetchManifest();
	FetchStorageRoots();
	RefreshCanvasList();
}

void SUnrealCanvasBoardBrowser::FetchStorageRoots()
{
	TWeakPtr<SUnrealCanvasBoardBrowser> WeakSelf = SharedThis(this);

	FUnrealCanvasServerClient::Get().FetchStorageRoots(
		[WeakSelf](bool bSuccess, TArray<FString>&& Roots, const FText& Error)
		{
			TSharedPtr<SUnrealCanvasBoardBrowser> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			if (!bSuccess)
			{
				// Not fatal to browsing -- the graph still draws -- but every node body will be empty,
				// so the reason is put where someone looking at those empty bodies will find it.
				Self->SummaryStorageRoots = Error;
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "[UnrealCanvasGraphEditor] %ls", *Error.ToString());
				return;
			}

			// Order is the contract: the server reads layer 0 first and falls through, and handing the
			// list over in any other order would resolve a shadowed copy of a result -- which looks
			// exactly like a stale cache and is nothing of the kind.
			Self->SummaryStorageRoots = FText::FromString(FString::Join(Roots, TEXT("\n")));
			FUnrealCanvasResultCache::Get().SetRoots(MoveTemp(Roots));

			UE_LOGF(LogUnrealCanvasGraphEditor, Log, "[UnrealCanvasGraphEditor] Storage roots (read order): %ls",
				*Self->SummaryStorageRoots.ToString().Replace(TEXT("\n"), TEXT(" | ")));

			// Redraw for the same reason the manifest does: a canvas opened before the roots
			// arrived drew every node body as "resolving storage…" and would otherwise stay that way.
			Self->RefreshShownCanvas();
		});
}

void SUnrealCanvasBoardBrowser::FetchManifest()
{
	TWeakPtr<SUnrealCanvasBoardBrowser> WeakSelf = SharedThis(this);

	FUnrealCanvasManifestCache::Get().EnsureLoaded(
		[WeakSelf](bool bSuccess, const FText& Error)
		{
			TSharedPtr<SUnrealCanvasBoardBrowser> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			if (!bSuccess)
			{
				// Not fatal to browsing, but it does mean the panel cannot say what any kind means,
				// so it says that rather than silently reporting every kind as unknown.
				Self->StatusText = FText::Format(
					LOCTEXT("ManifestFailed", "Node-kind manifest unavailable: {0}"), Error);
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "[UnrealCanvasGraphEditor] %ls", *Error.ToString());
				return;
			}

			Self->RefreshShownCanvas();
		});
}

void SUnrealCanvasBoardBrowser::RefreshCanvasList()
{
	if (bBusy)
	{
		return;
	}

	bBusy = true;
	StatusText = LOCTEXT("LoadingList", "Loading canvases…");

	TWeakPtr<SUnrealCanvasBoardBrowser> WeakSelf = SharedThis(this);

	FUnrealCanvasServerClient::Get().FetchCanvasList(
		[WeakSelf](bool bSuccess, TArray<FUnrealCanvasBoardListItem>&& Canvases, const FText& Error)
		{
			TSharedPtr<SUnrealCanvasBoardBrowser> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			Self->bBusy = false;

			if (!bSuccess)
			{
				Self->StatusText = Error;
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "[UnrealCanvasGraphEditor] %ls", *Error.ToString());
				return;
			}

			Self->AllCanvases.Reset(Canvases.Num());
			for (FUnrealCanvasBoardListItem& Item : Canvases)
			{
				Self->AllCanvases.Add(MakeShared<FUnrealCanvasBoardListItem>(MoveTemp(Item)));
			}

			// Newest first: with dozens of canvases the one you want is nearly always the one you
			// touched last. Unset mtimes sort to the bottom rather than to 1970.
			Self->AllCanvases.Sort([](const FCanvasPtr& A, const FCanvasPtr& B)
			{
				const uint64 TimeA = A->UpdatedAtMs.Get(0);
				const uint64 TimeB = B->UpdatedAtMs.Get(0);
				return TimeA > TimeB;
			});

			// The count line is ApplyFilter's to write, not this callback's: the list and the filter
			// together decide what is on screen, and two writers is how it came to read "101
			// canvas(es)." over a single filtered row.
			Self->bListLoaded = true;
			Self->ApplyFilter();
		});
}

void SUnrealCanvasBoardBrowser::OnFilterChanged(const FText& NewText)
{
	FilterText = NewText;
	ApplyFilter();
}

void SUnrealCanvasBoardBrowser::ApplyFilter()
{
	const FString Needle = FilterText.ToString().TrimStartAndEnd();

	VisibleCanvases.Reset(AllCanvases.Num());
	for (const FCanvasPtr& Canvas : AllCanvases)
	{
		// Match the id as well as the name: canvas ids are what tools, logs and the debug routes
		// quote, so pasting one in should find it.
		if (Needle.IsEmpty()
			|| Canvas->Name.Contains(Needle)
			|| Canvas->CanvasId.Contains(Needle))
		{
			VisibleCanvases.Add(Canvas);
		}
	}

	if (CanvasListView.IsValid())
	{
		CanvasListView->RequestListRefresh();
	}

	// Say what the list is actually showing. An unfiltered count left standing over a filtered list is
	// not merely stale -- when the filter matches nothing, the panel shows an empty list under a line
	// claiming a hundred canvases, which reads as the browser having broken rather than as a search
	// that found nothing.
	if (!bListLoaded)
	{
		return;
	}

	if (Needle.IsEmpty())
	{
		StatusText = FText::Format(
			LOCTEXT("ListLoaded", "{0} canvas(es)."), FText::AsNumber(AllCanvases.Num()));
	}
	else if (VisibleCanvases.Num() == 0)
	{
		StatusText = FText::Format(
			LOCTEXT("ListNoMatch", "No canvas matches '{0}'."), FText::FromString(Needle));
	}
	else
	{
		StatusText = FText::Format(
			LOCTEXT("ListFiltered", "{0} of {1} canvas(es) match '{2}'."),
			FText::AsNumber(VisibleCanvases.Num()),
			FText::AsNumber(AllCanvases.Num()),
			FText::FromString(Needle));
	}
}

TSharedRef<ITableRow> SUnrealCanvasBoardBrowser::MakeCanvasRow(FCanvasPtr Canvas, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(STableRow<FCanvasPtr>, OwnerTable)
		.Padding(4.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::FromString(Canvas->Name))
				.ToolTipText(FText::FromString(Canvas->CanvasId))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(Canvas->bPrivate
					? FText::Format(LOCTEXT("RowPrivate", "{0} · private"), FormatUpdatedAt(Canvas->UpdatedAtMs))
					: FormatUpdatedAt(Canvas->UpdatedAtMs))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.TextStyle(FAppStyle::Get(), "SmallText")
			]
		];
}

void SUnrealCanvasBoardBrowser::OnCanvasSelected(FCanvasPtr Canvas, ESelectInfo::Type SelectInfo)
{
	// Logged unconditionally, including the null case, and carrying the ESelectInfo: when a driven
	// click appears to do nothing, this line is what separates "the row was never clicked" from
	// "the handler ran and the open failed". Both happen; they need different fixes.
	UE_LOGF(LogUnrealCanvasGraphEditor, Log, "[UnrealCanvasGraphEditor] Selected '%ls' (SelectInfo=%d)",
		Canvas.IsValid() ? *Canvas->Name : TEXT("<none>"), static_cast<int32>(SelectInfo));

	if (Canvas.IsValid())
	{
		OpenCanvas(Canvas);
	}
}

void SUnrealCanvasBoardBrowser::OnCanvasClicked(FCanvasPtr Canvas)
{
	// Only the already-open case, because SListView fires this for EVERY click and the selection
	// change fires for the rest -- opening from both would fetch and parse each new canvas twice.
	if (!Canvas.IsValid() || !OpenDoc.IsValid() || OpenDoc->GetContainer().GetCanvasId() != Canvas->CanvasId)
	{
		return;
	}

	UE_LOGF(LogUnrealCanvasGraphEditor, Log, "[UnrealCanvasGraphEditor] Re-opening '%ls' (already selected).", *Canvas->Name);
	OpenCanvas(Canvas);
}

void SUnrealCanvasBoardBrowser::OpenCanvas(FCanvasPtr Canvas)
{
	StatusText = FText::Format(LOCTEXT("Opening", "Opening '{0}'…"), FText::FromString(Canvas->Name));

	const TSharedRef<FUnrealCanvasBoardServerContainer> Container =
		MakeShared<FUnrealCanvasBoardServerContainer>(Canvas->CanvasId, Canvas->Name);

	TWeakPtr<SUnrealCanvasBoardBrowser> WeakSelf = SharedThis(this);

	FUnrealCanvasBoardServerContainer::FetchAsync(Container,
		[WeakSelf, Container](bool bSuccess, const FText& Error)
		{
			TSharedPtr<SUnrealCanvasBoardBrowser> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			if (!bSuccess)
			{
				Self->StatusText = Error;
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "[UnrealCanvasGraphEditor] %ls", *Error.ToString());
				return;
			}

			TSharedRef<FUnrealCanvasBoardDoc> Doc = MakeShared<FUnrealCanvasBoardDoc>(Container);

			FText LoadError;
			if (!Doc->Load(LoadError))
			{
				Self->StatusText = LoadError;
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "[UnrealCanvasGraphEditor] %ls", *LoadError.ToString());
				return;
			}

			Self->OpenDoc = Doc;

			// Showing it is what summarises it: the graph view calls back with what it drew, for
			// whichever canvas ends up on screen.
			if (Self->GraphView.IsValid())
			{
				Self->GraphView->SetDocument(Doc);
			}
		});
}

void SUnrealCanvasBoardBrowser::RefreshShownCanvas()
{
	if (GraphView.IsValid())
	{
		GraphView->RefreshCurrent();
	}
}

void SUnrealCanvasBoardBrowser::ShowNodeDetails(const FUnrealCanvasNodeSelected& Selected)
{
	if (DetailsPanel.IsValid())
	{
		DetailsPanel->SetSelection(Selected);
	}
}

void SUnrealCanvasBoardBrowser::SummariseShownCanvas(const FUnrealCanvasBoardShown& Shown)
{
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc = Shown.Doc;
	const FUnrealCanvasGraphRebuildStats& Stats = Shown.Stats;

	if (!Doc->IsLoaded())
	{
		return;
	}

	const FUnrealCanvasNodeKindManifest& Manifest = FUnrealCanvasManifestCache::Get().GetManifest();
	const bool bManifestLoaded = FUnrealCanvasManifestCache::Get().IsLoaded();

	const TSharedPtr<FJsonObject>& Root = Doc->GetRoot();

	FString Name;
	Root->TryGetStringField(TEXT("name"), Name);
	SummaryName = FText::FromString(Name.IsEmpty() ? Doc->GetContainer().GetDisplayName() : Name);
	SummaryCanvasId = FText::FromString(Doc->GetContainer().GetCanvasId());

	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
	Root->TryGetArrayField(TEXT("nodes"), Nodes);
	Root->TryGetArrayField(TEXT("edges"), Edges);

	SummaryNodeCount = FText::AsNumber(Nodes ? Nodes->Num() : 0);
	SummaryEdgeCount = FText::AsNumber(Edges ? Edges->Num() : 0);

	// Counting kinds is the honest measure of how much of a real canvas this editor can model:
	// anything the manifest does not name is something the graph will not know how to draw.
	TMap<FString, int32> KindCounts;
	TSet<FString> UnknownKinds;

	// Faces are counted in the same pass, and by asking the document rather than the kind -- the same
	// rule the node body uses. A face that fails to parse simply is not counted here, which makes this
	// line a real check rather than a restatement of how many workflow nodes the canvas has.
	int32 FaceCount = 0;
	int32 FaceTileCount = 0;
	int32 FacePreviewCount = 0;
	TSet<FString> FaceChildCanvases;

	if (Nodes)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Nodes)
		{
			const TSharedPtr<FJsonObject>* Node = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Node) || !Node)
			{
				continue;
			}

			FString Kind;
			if (!(*Node)->TryGetStringField(TEXT("kind"), Kind) || Kind.IsEmpty())
			{
				continue;
			}

			++KindCounts.FindOrAdd(Kind);

			if (bManifestLoaded && !Manifest.FindKind(FName(*Kind)))
			{
				UnknownKinds.Add(Kind);
			}

			const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(*Node);
			if (Face.IsValid())
			{
				++FaceCount;
				FaceChildCanvases.Add(Face.ChildCanvasId);

				// Leaves, not entries: an entry can be unplaced (exposed but not shown) and a
				// trigger-flagged one owns two. What is on screen is what this should say -- and the
				// two counts are split by kind so they do not overlap.
				TArray<FUnrealCanvasFaceTileRef> Refs;
				if (Face.Layout.IsValid())
				{
					Face.Layout->CollectLeafRefs(Refs);
				}
				for (const FUnrealCanvasFaceTileRef& Ref : Refs)
				{
					(Ref.Kind == EUnrealCanvasFaceRefKind::Preview ? FacePreviewCount : FaceTileCount) += 1;
				}
			}
		}
	}

	SummaryFaces = FaceCount == 0
		? LOCTEXT("NoFaces", "none")
		: FText::Format(
			LOCTEXT("FaceCounts", "{0} face(s), {1} tile(s), {2} input preview(s), {3} child canvas(es)"),
			FText::AsNumber(FaceCount),
			FText::AsNumber(FaceTileCount),
			FText::AsNumber(FacePreviewCount),
			FText::AsNumber(FaceChildCanvases.Num()));

	KindCounts.ValueSort([](int32 A, int32 B) { return A > B; });

	TArray<FString> Lines;
	Lines.Reserve(KindCounts.Num());
	for (const TPair<FString, int32>& Pair : KindCounts)
	{
		Lines.Add(FString::Printf(TEXT("%s × %d"), *Pair.Key, Pair.Value));
	}
	SummaryKindHistogram = Lines.IsEmpty()
		? LOCTEXT("NoKinds", "—")
		: FText::FromString(FString::Join(Lines, TEXT("\n")));

	if (!bManifestLoaded)
	{
		// "0 unknown" would be a lie while there is nothing to compare against.
		SummaryUnknownKinds = LOCTEXT("ManifestPending", "manifest not loaded");
	}
	else if (UnknownKinds.IsEmpty())
	{
		SummaryUnknownKinds = LOCTEXT("AllKnown", "none");
	}
	else
	{
		TArray<FString> Sorted = UnknownKinds.Array();
		Sorted.Sort();
		SummaryUnknownKinds = FText::FromString(FString::Join(Sorted, TEXT(", ")));
	}

	SummaryRendered = FText::Format(
		LOCTEXT("RenderedCounts", "{0} node(s), {1} edge(s){2}"),
		FText::AsNumber(Stats.Nodes),
		FText::AsNumber(Stats.Edges),
		Stats.DanglingEdges > 0
			// Surfaced, not logged: an edge the document has and the graph does not draw means the
			// two disagree about the pin surface, and a wire that is simply missing from the picture
			// is the hardest kind of wrong to notice.
			? FText::Format(LOCTEXT("DanglingSuffix", " — {0} edge(s) reference a missing pin"),
				FText::AsNumber(Stats.DanglingEdges))
			: FText::GetEmpty());

	// "Opened" is only true at the root. Inside a child canvas the user did not open anything, they
	// went somewhere -- and saying "Opened 'Faces'" when the list selection still reads the parent is
	// the kind of small lie that makes a panel untrustworthy.
	//
	// Named by Shown.Label, NOT by SummaryName: below the root those are different answers, and the
	// breadcrumb already committed to one of them. SummaryName is the document's own `name`, which on
	// a real canvas is "Graph" for every subgraph it has.
	StatusText = Shown.Depth > 1
		? FText::Format(
			LOCTEXT("ShowingChild", "In '{0}' (depth {1}) — {2} node(s), {3} edge(s)."),
			Shown.Label, FText::AsNumber(Shown.Depth), SummaryNodeCount, SummaryEdgeCount)
		: FText::Format(
			LOCTEXT("Opened", "Opened '{0}' — {1} node(s), {2} edge(s)."),
			Shown.Label, SummaryNodeCount, SummaryEdgeCount);

	UE_LOGF(LogUnrealCanvasGraphEditor, Log, "[UnrealCanvasGraphEditor] %ls Drew %d node(s), %d edge(s), %d dangling.",
		*StatusText.ToString(), Stats.Nodes, Stats.Edges, Stats.DanglingEdges);
}

#undef LOCTEXT_NAMESPACE
