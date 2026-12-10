// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasMaximizedView.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasLiveMediaBudget.h"
#include "UnrealCanvasNodeActions.h"
#include "UnrealCanvasPreviewControlRow.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasRunLauncher.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasResultPresentation.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "SUnrealCanvasCompareWiper.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SUnrealCanvasPassStrip.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasMaximizedView"

namespace UnrealCanvasMaximizedDefs
{
	/** Longest edge a strip thumbnail is decoded to. Small on purpose: a node with thirty versions
	 *  builds thirty of these at once, and the point of a strip is recognition, not inspection. */
	static constexpr int32 StripTileDim = 96;

	static const FVector2f StripTileSize(112.f, 84.f);
}

void SUnrealCanvasMaximizedView::Construct(const FArguments& InArgs, const FUnrealCanvasMaximizedTarget& InTarget)
{
	OnClose = InArgs._OnClose;
	Target = InTarget;
	CompareTarget = InArgs._CompareTarget;

	// This border is opaque and covers everything, so every decoder still running in the graph behind it
	// is decoding for pixels nobody can see. The cap cannot notice that -- four viewers in eight slots
	// is not full -- so the graph is told to stand down for as long as this view is up. Measured on the
	// canvas this was found on: the tile the user maximized was decoding its video twice, once behind
	// the overlay and once in front of it.
	FUnrealCanvasLiveMediaBudget::Get().PushPriorityFloor(UnrealCanvasLiveMedia::ForegroundPriority);

	// A's history, and only A's. A compare has one version strip because it has one thing you are
	// stepping: the second side is the fixed reference you are stepping *against*, and a strip that
	// silently belonged to whichever node happened to be first would make Left/Right mean two things.
	Versions = FUnrealCanvasNodeResult::ListVersions(Target.NodeJson);

	ChildSlot
	[
		SNew(SBorder)
		// Opaque, and covering the whole surface. A translucent overlay over a graph reads as a modal
		// that failed to load; the point of maximizing is that the canvas gets out of the way.
		.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
		.Padding(0.f)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized")))
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				MakeHeader()
			]

			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			.Padding(8.f)
			[
				// Tagged because "the thing being looked at" and "a thumbnail of the thing being looked
				// at" are the same widget class: the version strip below is built from the same preview
				// factories, so a harness asking for the image under `UnrealCanvas.Maximized` gets the body
				// and every version tile at once and cannot tell which is which. Scoping to this box is
				// the only way to name the one the user is actually viewing.
				SAssignNew(BodyHost, SBox)
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Fill)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.Body")))
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				MakeVersionStrip()
			]
		]
	];

	// Bound before the first resolve so nothing can slip between them, and the same signal the node
	// body listens to -- one store, one broadcast, so the tile underneath and this view can never end
	// up on different passes.
	ActivePassChangedHandle =
		FUnrealCanvasViewStateStore::Get().OnActivePassChanged().AddSP(this, &SUnrealCanvasMaximizedView::OnActivePassChanged);

	// The active version, not the newest: it is what the node tile was already drawing, and a
	// maximize that quietly changed which version you were looking at would be a trap.
	ShowVersion(INDEX_NONE);
}

SUnrealCanvasMaximizedView::~SUnrealCanvasMaximizedView()
{
	FUnrealCanvasViewStateStore::Get().OnActivePassChanged().Remove(ActivePassChangedHandle);

	// By value and matched to the push, so nested foreground hosts unwind in any order.
	FUnrealCanvasLiveMediaBudget::Get().PopPriorityFloor(UnrealCanvasLiveMedia::ForegroundPriority);
}

TSharedRef<SWidget> SUnrealCanvasMaximizedView::MakeHeader()
{
	// Both names when comparing, in seam order, because the one thing a wipe cannot show you is which
	// half is which. Left-to-right rather than "A"/"B" labels over the picture: the order is already
	// visible on screen, so it only has to be *readable* somewhere, not annotated twice.
	const FText HeaderTitle = IsComparing()
		? FText::Format(LOCTEXT("CompareTitle", "{0}  |  {1}"), Target.Title, CompareTarget.Title)
		: Target.Title;

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
		.Padding(FMargin(8.f, 4.f))
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(HeaderTitle)
				.TextStyle(FAppStyle::Get(), "Graph.Node.NodeTitle")
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.Title")))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(12.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(this, &SUnrealCanvasMaximizedView::GetVersionLabel)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.VersionLabel")))
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				// Centred in the filler rather than given a slot of its own, so the tabs sit over the
				// middle of the picture below them and the header's ends stay where they were. Matches
				// where the web puts them (`MaximizedNodeView.tsx`), and empty for the overwhelming
				// majority of results -- an empty SBox is still a filler.
				SAssignNew(PassHost, SBox)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 8.f, 0.f)
			[
				// Whatever the viewer says about where the user is -- zoom for a still, position for a
				// video. Written by the preview, only displayed here, so this line needs no knowledge of
				// what kind of thing is on screen.
				SNew(STextBlock)
				.Text_Lambda([this]
				{
					if (!BodyFactory.IsValid() || !BodyWidget.IsValid())
					{
						return FText::GetEmpty();
					}

					const TSharedPtr<IUnrealCanvasNavigablePreview> Nav =
						BodyFactory->GetNavigation(BodyWidget.ToSharedRef());
					return Nav.IsValid() ? Nav->GetNavigationStatus() : FText::GetEmpty();
				})
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.Zoom")))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				// Whatever the viewer says it can be told to do. Empty for most results, and a host that
				// knows nothing about which viewer is below it -- see RebuildControlRow.
				SAssignNew(ControlHost, SBox)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 4.f, 0.f)
			[
				// What can be done to the NODE, as opposed to the controls next door, which are what can
				// be done to the VIEWER. Same registry the graph node draws from, so Save and the Content
				// Browser import behave identically in both places and neither file contains a list of
				// which buttons belong where. Everything is shown here -- a header has room, so it never
				// consults `bPrimary`.
				//
				// Maximize and Delete are left unbound: this view IS the maximize, and a node deleted from
				// under the picture you are looking at would leave the overlay showing a result whose node
				// no longer exists. Nothing filters them out; they simply have no operation to call.
				MakeActionStrip()
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				// Deliberately not "back to fit": since the 3D viewer became navigable this one button
				// also reframes a mesh, and "fit" is a statement about a picture. One button, one
				// sentence, whatever is below it.
				.ToolTipText(LOCTEXT("ResetViewTip", "Back to the default view."))
				// Present only when there is a view to reset, so it never offers to undo nothing. Asked as
				// its own question rather than read off the status text next door: an image at fit says
				// "Fit", which is worth showing and is not a view to go back to, so keying the button off
				// a non-empty readout drew a live Reset on an untouched picture.
				.Visibility_Lambda([this]
				{
					if (!BodyFactory.IsValid() || !BodyWidget.IsValid())
					{
						return EVisibility::Collapsed;
					}

					const TSharedPtr<IUnrealCanvasNavigablePreview> Nav =
						BodyFactory->GetNavigation(BodyWidget.ToSharedRef());
					return Nav.IsValid() && Nav->HasNavigationState()
						? EVisibility::Visible
						: EVisibility::Collapsed;
				})
				.OnClicked_Lambda([this]
				{
					if (BodyFactory.IsValid() && BodyWidget.IsValid())
					{
						if (const TSharedPtr<IUnrealCanvasNavigablePreview> Nav =
								BodyFactory->GetNavigation(BodyWidget.ToSharedRef()))
						{
							Nav->ResetNavigation();
						}
					}
					return FReply::Handled();
				})
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.Reset")))
				[
					SNew(STextBlock).Text(LOCTEXT("ResetView", "Reset view"))
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(LOCTEXT("CloseTip", "Close (Esc or Space)."))
				.OnClicked_Lambda([this] { OnClose.ExecuteIfBound(); return FReply::Handled(); })
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.Close")))
				[
					SNew(STextBlock).Text(LOCTEXT("Close", "✕ Close"))
				]
			]
		];
}

TSharedRef<SWidget> SUnrealCanvasMaximizedView::MakeActionStrip()
{
	return UnrealCanvasNodeActions::BuildStrip(
		[this]()
		{
			FUnrealCanvasNodeActionContext Context;
			Context.CanvasId = Target.CanvasId;
			Context.NodeId = Target.NodeId;

			// A: the node whose history the strip below is stepping. A compare has two results on screen
			// and one of them is the fixed reference, so a Save that acted on "whichever half you meant"
			// would be a Save you cannot predict. The header already names A first for the same reason.
			Context.NodeJson = Target.NodeJson;

			// The document the graph view was holding when it opened this overlay, handed over on the
			// target. NOT `FUnrealCanvasBoardDocCache::Find(CanvasId)`, which was the first version and was
			// wrong in a way that shows as an empty strip rather than as an error: that cache holds only
			// what was fetched THROUGH it -- the canvases a face or a container pulled in -- while the
			// canvas on screen arrived through its own container and was never a member. Find answered
			// null, the context failed IsValid, and every button collapsed.
			Context.Doc = Target.Doc;
			Context.CanvasPath = FUnrealCanvasRunLauncher::ResolveCanvasPath(Target.CanvasId);
			return Context;
		},
		TEXT("Maximized"));
}

/**
 * The viewer's own controls, drawn from a description rather than from knowledge of the viewer.
 *
 * Nothing in here names a viewer, a node kind or a control: the row is whatever
 * `IUnrealCanvasPreviewControls::GetPreviewControls` returned, so a viewer that grows a control gets it on
 * screen with no edit to this file -- which is the same rule the body itself follows through the
 * factory registry. That is the whole reason the controls are described (id, label, kind, closures)
 * instead of being an enum this function switches on.
 *
 * Rebuilt when the body is, and only then. Availability is *not* baked in here: each control's
 * `IsAvailable` is bound as the widget's visibility and re-read every frame, because what a viewer can
 * do changes without anything being rebuilt -- an import finishing, or a version step from a rigged
 * mesh to an unrigged one.
 */
TArray<FUnrealCanvasPreviewControl> SUnrealCanvasMaximizedView::CurrentControls() const
{
	if (BodyFactory.IsValid() && BodyWidget.IsValid())
	{
		if (const TSharedPtr<IUnrealCanvasPreviewControls> Source = BodyFactory->GetControls(BodyWidget.ToSharedRef()))
		{
			return Source->GetPreviewControls();
		}
	}
	return {};
}

TArray<TSharedPtr<FJsonValue>> SUnrealCanvasMaximizedView::DescribeControls() const
{
	// Read through `CurrentControls` rather than off the widgets in `ControlHost`, and the difference
	// is the whole point. A row built from a stale list and a row built from a fresh one look identical
	// in a screenshot and identical to a widget census; asking the viewer again is the only way the
	// channel can disagree with the bar, which is the disagreement worth catching.
	TArray<TSharedPtr<FJsonValue>> Out;
	for (const FUnrealCanvasPreviewControl& Control : CurrentControls())
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("id"), Control.Id.ToString());
		Entry->SetStringField(
			TEXT("kind"), Control.Kind == EUnrealCanvasPreviewControlKind::Toggle ? TEXT("toggle") : TEXT("action"));

		// Availability is published for every control, including the ones that are on -- a bar where the
		// skeleton pair is missing and a bar where it is present-but-unavailable are the two answers this
		// contract exists to keep apart, and only one of them is visible on screen.
		Entry->SetBoolField(TEXT("available"), !Control.IsAvailable || Control.IsAvailable());

		// Only for toggles, and only when they can answer. An action has no checked state, and a
		// `false` on every button would read as "off" rather than "not applicable".
		if (Control.Kind == EUnrealCanvasPreviewControlKind::Toggle && Control.IsChecked)
		{
			Entry->SetBoolField(TEXT("checked"), Control.IsChecked());
		}

		Out.Add(MakeShared<FJsonValueObject>(Entry));
	}
	return Out;
}

TSharedPtr<FJsonObject> SUnrealCanvasMaximizedView::DescribeNavigation() const
{
	if (!BodyFactory.IsValid() || !BodyWidget.IsValid())
	{
		return nullptr;
	}

	const TSharedPtr<IUnrealCanvasNavigablePreview> Nav = BodyFactory->GetNavigation(BodyWidget.ToSharedRef());
	if (!Nav.IsValid())
	{
		return nullptr;
	}

	// Asked of the *live* body, not read from `CarriedNavigation`, for the same reason DescribeControls
	// asks the viewer: the carried copy is what was offered, and the question a gate needs answered is
	// what was accepted. A restore that was declined, or applied and then overwritten by framing, shows
	// up here as a mismatch and nowhere else.
	const FUnrealCanvasNavigationState State = Nav->SaveNavigation();
	if (!State.IsValid())
	{
		return nullptr;
	}

	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("schema"), State.Schema.ToString());
	Out->SetObjectField(TEXT("data"), State.Data);
	return Out;
}

void SUnrealCanvasMaximizedView::RebuildControlRow()
{
	if (!ControlHost.IsValid())
	{
		return;
	}

	// The row itself moved to UnrealCanvasViewers when the Canvas host turned out to need the identical widget.
	// Rebuilt rather than held, because a control's closures point at one viewer instance.
	ControlHost->SetContent(UnrealCanvasPreviewControls::MakeControlRow(CurrentControls()));
}

TSharedRef<SWidget> SUnrealCanvasMaximizedView::MakeVersionStrip()
{
	// One version is not a history. Showing a strip of one would be a control that can only ever
	// re-select what is already selected.
	if (Versions.Num() < 2)
	{
		return SNullWidget::NullWidget;
	}

	SAssignNew(VersionStrip, SScrollBox)
		.Orientation(Orient_Horizontal)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.Versions")));

	RebuildVersionTiles();

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
		.Padding(4.f)
		[
			VersionStrip.ToSharedRef()
		];
}

void SUnrealCanvasMaximizedView::RebuildVersionTiles()
{
	if (!VersionStrip.IsValid())
	{
		return;
	}

	VersionStrip->ClearChildren();
	VersionTiles.Reset();

	for (const FUnrealCanvasVersionRef& Version : Versions)
	{
		const TSharedRef<SWidget> Tile = MakeVersionTile(Version);
		VersionTiles.Add(Version.Index, Tile);

		VersionStrip->AddSlot()
		.Padding(4.f)
		[
			Tile
		];
	}

	// The selection survives a rebuild in `SelectedIndex`, but the scroll position does not -- and a
	// strip that jumped back to its oldest tile every time a document arrived would look like it had
	// lost the user's place.
	ScrollSelectedIntoView();
}

void SUnrealCanvasMaximizedView::ScrollSelectedIntoView()
{
	if (!VersionStrip.IsValid())
	{
		return;
	}

	if (const TSharedPtr<SWidget>* Tile = VersionTiles.Find(SelectedIndex))
	{
		// Queued rather than applied: SScrollBox settles this on its next tick, which is the only point
		// at which the strip has a geometry to scroll within. Centred, because a tile flush against the
		// edge reads as the end of the history rather than as the middle of it.
		VersionStrip->ScrollDescendantIntoView(
			*Tile, /*InAnimateScroll*/ false, EDescendantScrollDestination::Center);
	}
}

TSharedRef<SWidget> SUnrealCanvasMaximizedView::MakeVersionTile(const FUnrealCanvasVersionRef& Version)
{
	const int32 Index = Version.Index;

	// Resolved eagerly, which is affordable because a strip tile asks for a 96px mip the server has
	// usually already baked. If a node with a hundred versions ever makes this hurt, the fix is to
	// resolve on scroll-into-view -- not to cache here, which would go stale the moment a run lands.
	const FUnrealCanvasNodeResult Own = FUnrealCanvasNodeResult::Resolve(
		Target.NodeJson, Target.CanvasId, FUnrealCanvasResultCache::Get(), Index);

	// A container's tiles are snapshots and a snapshot names a canvas, so every tile of a subgraph's
	// history draws nothing without the same walk the body does. Read from documents ALREADY IN HAND
	// and never requested: a subgraph with thirty versions names thirty canvases, and fetching them to
	// fill a thumbnail strip would spend thirty round trips on pictures the size of a postage stamp.
	// The one canvas that does arrive -- the body's -- rebuilds the strip, which is where a tile that
	// can be filled gets filled.
	const UnrealCanvasDisplaySource::FTarget Display =
		Own.bIsSnapshot && !Own.ChildCanvasId.IsEmpty()
			? UnrealCanvasDisplaySource::ResolveCanvasTarget(Own.ChildCanvasId)
			: UnrealCanvasDisplaySource::FTarget{};

	const bool bViaContainer = Display.bViaContainer && Display.NodeJson.IsValid();

	const FUnrealCanvasNodeResult Result = bViaContainer
		? FUnrealCanvasNodeResult::Resolve(Display.NodeJson, Display.CanvasId, FUnrealCanvasResultCache::Get())
		: Own;

	FUnrealCanvasPreviewContext Context = FUnrealCanvasPreviewContext::FromNodeResult(
		Result,
		bViaContainer ? Display.CanvasId : Target.CanvasId,
		bViaContainer ? Display.NodeId : Target.NodeId);
	Context.DesiredMaxDim = UnrealCanvasMaximizedDefs::StripTileDim;
	// A tile is for choosing, not for looking: no playing video, and the wheel over the strip should
	// scroll the strip rather than zoom whatever happens to be under it.
	Context.bAllowLiveMedia = false;
	Context.bAllowNavigation = false;

	const UnrealCanvasResultPresentation::FPresentation Presented =
		UnrealCanvasResultPresentation::Present(Context, Result);

	// Note for whoever reads a surprising tile: for a NON-active version with no cache entry of its
	// own, resolution falls back to the node's params, which is the node's *input* file. That is the
	// same answer the node body gives for the same node, and body/strip agreement is worth more here
	// than a special case that would make the two disagree.
	TSharedRef<SWidget> Thumb = Presented.Widget.IsValid()
		? Presented.Widget.ToSharedRef()
		: StaticCastSharedRef<SWidget>(
			SNew(STextBlock)
			.Text(Version.Type.IsEmpty() ? LOCTEXT("VersionNoPreview", "—") : FText::FromString(Version.Type))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Justification(ETextJustify::Center));

	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ContentPadding(2.f)
		// A pointer target, not a keyboard stop. Keyboard access to versions is Left/Right on the
		// overlay, which is better than tabbing through a hundred thumbnails -- and a focusable tile
		// would hold an invisible focus (this style draws no ring) that the arrow keys then belong to.
		.IsFocusable(false)
		.ToolTipText(Version.CreatedAt.IsEmpty()
			? FText::FromString(Version.Id)
			: FormatCreatedAt(Version.CreatedAt))
		.OnClicked_Lambda([this, Index] { ShowVersion(Index); return FReply::Handled(); })
		.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.Maximized.Version.%d"), Index)))
		[
			SNew(SBorder)
			// The selected tile is outlined rather than tinted: a thumbnail strip is mostly picture,
			// and a tint over an arbitrary image is not reliably visible.
			.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
			.BorderBackgroundColor_Lambda([this, Index]
			{
				return SelectedIndex == Index
					? FSlateColor(FLinearColor(0.15f, 0.55f, 1.f))
					: FSlateColor(FLinearColor(0.f, 0.f, 0.f, 0.f));
			})
			.Padding(2.f)
			[
				SNew(SBox)
				.WidthOverride(UnrealCanvasMaximizedDefs::StripTileSize.X)
				.HeightOverride(UnrealCanvasMaximizedDefs::StripTileSize.Y)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					Thumb
				]
			]
		];
}

UnrealCanvasDisplaySource::FTarget SUnrealCanvasMaximizedView::ResolveDisplay(
	const FUnrealCanvasMaximizedTarget& InTarget, const FUnrealCanvasNodeResult& OwnResult)
{
	// ── Which canvas answers for this version ────────────────────────────────
	// A snapshot naming a canvas the container no longer points at is a HISTORICAL run, and the live
	// walk would answer for the current one -- so stepping back through a subgraph's versions would
	// show today's image under every one of yesterday's labels. Pivoting onto the snapshot's own canvas
	// is the same move the web makes (`pinnedSnapshotCanvasId`, MaximizedNodeView.tsx:181), and it is
	// decided by what the version IS, not by the node's kind: the web gates its pivot on
	// `kind === "subgraph"`, which this module is not allowed to know and does not need to.
	//
	// Only when it names a DIFFERENT canvas. For the active version the two agree (measured over the
	// corpus: zero disagreements), and the live walk is the better of two equal answers because it
	// carries the re-run fallback that keeps the last good image up while the next one generates.
	const FString LiveChildId = UnrealCanvasChildCanvas::ResolveLiveId(InTarget.NodeJson);
	const bool bPinned = OwnResult.bIsSnapshot
		&& !OwnResult.ChildCanvasId.IsEmpty()
		&& OwnResult.ChildCanvasId != LiveChildId;

	const UnrealCanvasDisplaySource::FTarget Display = bPinned
		? UnrealCanvasDisplaySource::ResolveCanvasTarget(OwnResult.ChildCanvasId)
		: UnrealCanvasDisplaySource::ResolveTarget(InTarget.NodeJson, InTarget.CanvasId, InTarget.NodeId);

	// The walk reads documents and never fetches one -- it runs inside a redraw. Anything it needed
	// comes back as an id to ask for, and the answer arrives as a rebuild.
	RequestCanvas(Display.PendingCanvasId);
	RequestCanvas(Display.FallbackCanvasId);

	return Display;
}

void SUnrealCanvasMaximizedView::RequestCanvas(const FString& CanvasId)
{
	if (CanvasId.IsEmpty() || RequestedCanvasIds.Contains(CanvasId))
	{
		return;
	}

	// Recorded BEFORE the request: the cache may call back inline, and a callback that redrew and came
	// back here would ask for the same document again.
	RequestedCanvasIds.Add(CanvasId);

	FUnrealCanvasBoardDocCache::Get().Request(CanvasId,
		[WeakSelf = TWeakPtr<SUnrealCanvasMaximizedView>(
			StaticCastSharedRef<SUnrealCanvasMaximizedView>(AsShared()))](TSharedPtr<FUnrealCanvasBoardDoc>)
		{
			if (const TSharedPtr<SUnrealCanvasMaximizedView> Self = WeakSelf.Pin())
			{
				// The strip too, not just the body: a container's tiles are resolved through the same
				// document, so without this the body fills in and the history under it stays blank.
				Self->RebuildVersionTiles();
				Self->ShowVersion(Self->SelectedIndex);
			}
		});
}

void SUnrealCanvasMaximizedView::SetActivePass(const FString& PassId, FUnrealCanvasViewKey Key)
{
	// Write only -- the redraw arrives via the store's broadcast. See SUnrealCanvasNode::SetActivePass.
	FUnrealCanvasViewStateStore::Get().SetActivePass(Key, PassId);
}

void SUnrealCanvasMaximizedView::OnActivePassChanged(const FUnrealCanvasViewKey& Key)
{
	if (Key == DisplayViewKey)
	{
		ShowVersion(SelectedIndex);
	}
}

SUnrealCanvasMaximizedView::FSideBuild SUnrealCanvasMaximizedView::BuildSide(
	const FUnrealCanvasMaximizedTarget& InTarget, int32 VersionIndex)
{
	FSideBuild Out;

	// The node's OWN result at the requested version. For anything that is not a container this is the
	// whole answer; for a container it is a snapshot, which names a canvas rather than a file.
	const FUnrealCanvasNodeResult Own = FUnrealCanvasNodeResult::Resolve(
		InTarget.NodeJson, InTarget.CanvasId, FUnrealCanvasResultCache::Get(), VersionIndex);

	// Whatever Resolve settled on, not what was asked for: passing INDEX_NONE means "the active one"
	// and an out-of-range index falls back to it, so this is the only honest source for which version
	// is actually on screen.
	Out.VersionIndex = Own.VersionIndex;

	const UnrealCanvasDisplaySource::FTarget Display = ResolveDisplay(InTarget, Own);
	Out.PendingCanvasId = Display.PendingCanvasId;

	const bool bViaContainer = Display.bViaContainer && Display.NodeJson.IsValid();

	// The inner producer's ACTIVE version, not this container's version index -- the index is a
	// position in the container's own history and means nothing inside the child canvas.
	FUnrealCanvasNodeResult Result = bViaContainer
		? FUnrealCanvasNodeResult::Resolve(Display.NodeJson, Display.CanvasId, FUnrealCanvasResultCache::Get())
		: Own;

	const TSharedPtr<FJsonObject> ResultJson = bViaContainer ? Display.NodeJson : InTarget.NodeJson;
	const FString ResultCanvasId = bViaContainer ? Display.CanvasId : InTarget.CanvasId;
	const FString ResultNodeId = bViaContainer ? Display.NodeId : InTarget.NodeId;

	// ── Which picture of several ─────────────────────────────────────────────
	// An Unreal Render lands Beauty, Depth and Normal in one version. Keyed on the RESOLVED node, which
	// is the same key the node tile uses -- so the pass picked here is the pass the tile shows, and
	// entering the subgraph shows it on the producer itself.
	Out.ViewKey = FUnrealCanvasViewKey{ResultCanvasId, ResultNodeId};
	Out.ActivePass = FUnrealCanvasViewStateStore::Get().GetActivePass(Out.ViewKey, ResultJson);
	Result.SelectPass(Out.ActivePass);

	// Asked of the result rather than of its files -- see SUnrealCanvasNode's copy of this line. `SelectPass`
	// promotes the chosen file to the front, so `Files` is no longer producer order.
	Out.PassIds = Result.GetPassIds();

	FUnrealCanvasPreviewContext Context =
		FUnrealCanvasPreviewContext::FromNodeResult(Result, ResultCanvasId, ResultNodeId);

	// Full resolution: the whole reason to be here is to see the artifact rather than a tile of it.
	Context.DesiredMaxDim = 0;
	Context.bAllowLiveMedia = true;
	Context.bAllowNavigation = true;

	const UnrealCanvasResultPresentation::FPresentation Presented =
		UnrealCanvasResultPresentation::Present(Context, Result);

	Out.Widget = Presented.Widget;
	Out.Factory = Presented.Factory;
	Out.Reason = Presented.Reason;

	return Out;
}

void SUnrealCanvasMaximizedView::ShowVersion(int32 VersionIndex)
{
	// A document arriving inline lands a redraw inside the redraw that asked for it; the inner one
	// would set the content and the outer one would then overwrite it with the staler answer it started
	// from. Dropped rather than queued -- the outer build is about to read the cache the inner just
	// filled.
	if (bShowingVersion)
	{
		return;
	}
	TGuardValue<bool> Guard(bShowingVersion, true);

	// Read the seam back before it is destroyed. Everything below rebuilds the body, and the wiper is
	// part of the body -- so this is the only moment the position the user dragged to still exists.
	if (CompareWiper.IsValid())
	{
		CompareWipe = CompareWiper->GetWipe();
		CompareWiper.Reset();
	}

	const FSideBuild A = BuildSide(Target, VersionIndex);

	SelectedIndex = A.VersionIndex;

	// Kept so a pass-change broadcast can be matched without re-walking. Set here rather than in
	// Construct because a version step can move it: two snapshots of a container can deliver from two
	// different inner nodes.
	//
	// Side A's, not the compare's. A pass change on B redraws nothing, which is right: B is the fixed
	// reference, and the header's tabs are a control over the thing you are stepping.
	DisplayViewKey = A.ViewKey;

	if (PassHost.IsValid())
	{
		// One picture is not a choice. An empty host rather than a hidden strip, so the header's centre
		// is not reserving space for tabs that will never appear.
		PassHost->SetContent(A.PassIds.Num() < 2
			? SNullWidget::NullWidget
			: StaticCastSharedRef<SWidget>(
				SNew(SUnrealCanvasPassStrip)
				.PassIds(A.PassIds)
				.ActivePass(A.ActivePass)
				.OnPassPicked(
					FUnrealCanvasOnPassPicked::CreateSP(this, &SUnrealCanvasMaximizedView::SetActivePass, A.ViewKey))));
	}

	// ── Where the user was looking ───────────────────────────────────────────
	// Taken from the body about to be discarded, because that is the only moment it exists: below, the
	// old widget is dropped and a brand new one is built framed on its own content, so without this the
	// orbit you set and the zoom you pushed in are gone every time you press Right. Kept opaque -- this
	// view has no idea whether it is holding a camera, a playhead or nothing, and the day it finds out
	// is the day "keep the view" becomes a per-viewer-family branch here.
	//
	// A viewer that reports nothing leaves what was carried alone -- unless it is the viewer that was
	// holding it. Those are two different silences and `bCarriedAccepted` is what separates them: an
	// image asked to take a mesh orbit never had an opinion about that camera, so stepping mesh → image
	// → mesh must arrive back on it; whereas a mesh that took the camera and now reports none has been
	// reset, and carrying the state it just discarded would make Reset view followed by Right bring the
	// discarded view back.
	if (BodyFactory.IsValid() && BodyWidget.IsValid())
	{
		if (const TSharedPtr<IUnrealCanvasNavigablePreview> OldNav = BodyFactory->GetNavigation(BodyWidget.ToSharedRef()))
		{
			const FUnrealCanvasNavigationState Saved = OldNav->SaveNavigation();
			if (Saved.IsValid())
			{
				CarriedNavigation = Saved;
				// It produced it, so it evidently speaks it -- and the *next* empty save from this
				// family is then a reset rather than a shrug.
				bCarriedAccepted = true;
			}
			else if (bCarriedAccepted)
			{
				CarriedNavigation = {};
				bCarriedAccepted = false;
			}
		}
	}

	BodyFactory = A.Factory;
	BodyWidget = A.Widget;

	ScrollSelectedIntoView();

	if (BodyWidget.IsValid())
	{
		BodyHost->SetContent(MakeBodyContent(A));

		// Offered, not imposed: the receiver checks the schema and declines anything foreign, which is
		// the normal case when a mesh version and an image version sit next to each other in one
		// history. Kept on refusal rather than cleared -- stepping mesh → image → mesh should land back
		// on the camera, and the image in the middle is not evidence the camera is stale.
		if (CarriedNavigation.IsValid())
		{
			const TSharedPtr<IUnrealCanvasNavigablePreview> NewNav = BodyFactory->GetNavigation(BodyWidget.ToSharedRef());
			// The answer is kept, not discarded: it is the only place the host learns whether this body
			// speaks what it is holding, which is what the save above needs one step later.
			bCarriedAccepted = NewNav.IsValid() && NewNav->RestoreNavigation(CarriedNavigation);
		}

		RebuildControlRow();
		return;
	}

	BodyFactory.Reset();
	RebuildControlRow();

	// The same words the node tile uses, from the same chain -- with two additions. At tile size an
	// empty body is ambiguous, at this size it is alarming, so a version that genuinely has nothing
	// says so; and a container still waiting on a canvas document has not failed to find anything yet,
	// which is a different sentence from having looked and found nothing.
	FText Reason = A.Reason;
	if (Reason.IsEmpty())
	{
		Reason = A.PendingCanvasId.IsEmpty()
			? LOCTEXT("NothingToShow", "This version has no result to show.")
			: LOCTEXT("LoadingChildCanvas", "Loading this subgraph's canvas…");
	}

	BodyHost->SetContent(
		SNew(STextBlock)
		.Text(Reason)
		.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		.AutoWrapText(true)
		.Justification(ETextJustify::Center)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Maximized.Empty"))));
}

TSharedRef<SWidget> SUnrealCanvasMaximizedView::MakeBodyContent(const FSideBuild& A)
{
	const TSharedRef<SWidget> AWidget = A.Widget.ToSharedRef();

	if (!IsComparing())
	{
		return AWidget;
	}

	// ── Side B is built at ITS active version, always ────────────────────────
	// The web steps B and pins A; this steps A and pins B. Same gesture read the other way round, and
	// this direction is the one that keeps the rest of the overlay coherent: the version strip, the
	// "Version 3 of 7" label and the arrow keys are all already about A, so pinning A would leave three
	// controls describing the half that never moves.
	const FSideBuild B = BuildSide(CompareTarget, INDEX_NONE);

	// The second side never gets the "no result" *treatment* -- the sentence, yes, but centred in half a
	// picture where it reads as an error in the compare rather than as a fact about that node. Kept
	// deliberately quiet for the same reason.
	TSharedPtr<SWidget> BContent = B.Widget;
	if (!BContent.IsValid())
	{
		FText Reason = B.Reason;
		if (Reason.IsEmpty())
		{
			Reason = B.PendingCanvasId.IsEmpty()
				? LOCTEXT("CompareNothingToShow", "Nothing to show on this side.")
				: LOCTEXT("CompareLoading", "Loading…");
		}

		BContent = SNew(STextBlock)
			.Text(Reason)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AutoWrapText(true)
			.Justification(ETextJustify::Center)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Compare.Empty")));
	}

	// Asked of the factories rather than assumed from the file types. Two images do not necessarily
	// share a navigation schema, and an image against a mesh may well -- what makes the sides track each
	// other is whether the receiver accepts what the driver sends, which only the viewers can answer.
	const TSharedPtr<IUnrealCanvasNavigablePreview> ANav = A.Factory.IsValid()
		? A.Factory->GetNavigation(AWidget)
		: nullptr;

	const TSharedPtr<IUnrealCanvasNavigablePreview> BNav = (B.Factory.IsValid() && B.Widget.IsValid())
		? B.Factory->GetNavigation(B.Widget.ToSharedRef())
		: nullptr;

	// Asked the same way, and separately, because the two axes are independent: two stills share a view
	// and have no playhead, two videos have both, an image against a video has only the view. Both sides
	// autoplay here (`bAllowLiveMedia` is true for each, see BuildSide), so without this the compare
	// shows two clips running at whatever offset they happened to open at -- and B cannot be paused at
	// all, being hit-test-invisible.
	const TSharedPtr<IUnrealCanvasPlayablePreview> APlay = A.Factory.IsValid()
		? A.Factory->GetPlayback(AWidget)
		: nullptr;

	const TSharedPtr<IUnrealCanvasPlayablePreview> BPlay = (B.Factory.IsValid() && B.Widget.IsValid())
		? B.Factory->GetPlayback(B.Widget.ToSharedRef())
		: nullptr;

	return SAssignNew(CompareWiper, SUnrealCanvasCompareWiper)
		.LeftContent(AWidget)
		.RightContent(BContent)
		.LeftNavigation(ANav)
		.RightNavigation(BNav)
		.LeftPlayback(APlay)
		.RightPlayback(BPlay)
		.Wipe(CompareWipe);
}

TSharedPtr<FJsonObject> SUnrealCanvasMaximizedView::DescribeCompare() const
{
	if (!IsComparing())
	{
		return nullptr;
	}

	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("aCanvasId"), Target.CanvasId);
	Out->SetStringField(TEXT("aNodeId"), Target.NodeId);
	Out->SetStringField(TEXT("bCanvasId"), CompareTarget.CanvasId);
	Out->SetStringField(TEXT("bNodeId"), CompareTarget.NodeId);

	// The two facts a screenshot cannot carry. `wipe` because a seam that stopped responding to the
	// drag looks exactly like one that was never dragged; `linked` because two sides that have stopped
	// sharing a view still show two pictures with a line between them -- it just is not a comparison
	// any more.
	Out->SetNumberField(TEXT("wipe"), CompareWiper.IsValid() ? CompareWiper->GetWipe() : CompareWipe);
	Out->SetBoolField(TEXT("linked"), CompareWiper.IsValid() && CompareWiper->IsLinked());

	// The transport axis, reported separately from `linked` because a pairing can have one and not the
	// other. Two videos share a playhead and no view; two stills the reverse. A single "synced" flag
	// would be false for both of those and true for neither.
	Out->SetBoolField(TEXT("playbackLinked"), CompareWiper.IsValid() && CompareWiper->IsPlaybackLinked());

	// Both sides' views as the viewers themselves report them. `linked` above is about the wiring;
	// these are about the result, and the difference is the whole failure mode -- a follower that
	// declines every push stays linked and stops following. Written only when a side has a view to
	// report, matching `navState`, so an absent key means "nothing to say" rather than "not asked".
	if (CompareWiper.IsValid())
	{
		auto Publish = [&Out](const TCHAR* Field, const FUnrealCanvasNavigationState& State)
		{
			if (!State.IsValid())
			{
				return;
			}
			const TSharedRef<FJsonObject> Side = MakeShared<FJsonObject>();
			Side->SetStringField(TEXT("schema"), State.Schema.ToString());
			Side->SetObjectField(TEXT("data"), State.Data);
			Out->SetObjectField(Field, Side);
		};
		Publish(TEXT("aNav"), CompareWiper->GetLeaderNavigation());
		Publish(TEXT("bNav"), CompareWiper->GetFollowerNavigation());

		// Each side's own account of its playhead, for the same reason the nav readouts are asked of the
		// viewers: a wiper reporting what it pushed would agree with itself no matter what the follower
		// did with it. `ms` alongside `ticks` because every assertion about drift is written in
		// milliseconds and a reader should not have to divide by 10,000 to see what failed.
		auto PublishTransport = [&Out](const TCHAR* Field, const FUnrealCanvasPlaybackTransport& T)
		{
			if (!T.IsValid())
			{
				return;
			}
			const TSharedRef<FJsonObject> Side = MakeShared<FJsonObject>();
			Side->SetNumberField(TEXT("ticks"), static_cast<double>(T.Ticks));
			Side->SetNumberField(TEXT("ms"), static_cast<double>(T.Ticks) / ETimespan::TicksPerMillisecond);
			Side->SetNumberField(TEXT("durationMs"), static_cast<double>(T.DurationTicks) / ETimespan::TicksPerMillisecond);
			Side->SetBoolField(TEXT("playing"), T.bPlaying);
			Out->SetObjectField(Field, Side);
		};
		PublishTransport(TEXT("aPlayback"), CompareWiper->GetLeaderTransport());
		PublishTransport(TEXT("bPlayback"), CompareWiper->GetFollowerTransport());
	}

	return Out;
}

FText SUnrealCanvasMaximizedView::GetVersionLabel() const
{
	if (Versions.Num() == 0)
	{
		return LOCTEXT("NoVersions", "No versions yet");
	}

	// One-based for display. The strip's tags stay zero-based because they are `versions[]` indices,
	// and a harness assertion should name the array position rather than the label.
	const FText Position = FText::Format(
		LOCTEXT("VersionPosition", "Version {0} of {1}"),
		FText::AsNumber(SelectedIndex + 1),
		FText::AsNumber(Versions.Num()));

	if (!Versions.IsValidIndex(SelectedIndex))
	{
		return Position;
	}

	const FUnrealCanvasVersionRef& Version = Versions[SelectedIndex];

	FString Suffix;
	if (!Version.Type.IsEmpty())
	{
		Suffix += TEXT(" · ") + Version.Type;
	}
	if (!Version.CreatedAt.IsEmpty())
	{
		Suffix += TEXT(" · ") + FormatCreatedAt(Version.CreatedAt).ToString();
	}

	return Suffix.IsEmpty()
		? Position
		: FText::Format(LOCTEXT("VersionPositionDetail", "{0}{1}"), Position, FText::FromString(Suffix));
}

FText SUnrealCanvasMaximizedView::FormatCreatedAt(const FString& Raw)
{
	FDateTime When;
	bool bParsed = false;

	if (Raw.IsNumeric() && !Raw.Contains(TEXT(".")) && !Raw.Contains(TEXT("-")))
	{
		int64 Millis = 0;
		LexFromString(Millis, *Raw);
		When = FDateTime::FromUnixTimestamp(Millis / 1000);
		bParsed = true;
	}
	else
	{
		bParsed = FDateTime::ParseIso8601(*Raw, When);
	}

	// A sanity window rather than a format check: a mis-scaled timestamp (seconds read as
	// milliseconds, or the other way round) parses perfectly and prints a plausible-looking lie.
	// Nothing in this product existed before 2020, and nothing it writes is dated after 2100.
	if (!bParsed || When.GetYear() < 2020 || When.GetYear() > 2100)
	{
		return FText::FromString(Raw);
	}

	// Both paths above yield UTC; the user generated this on their own clock, so show theirs. Formatted
	// against the invariant zone AFTER shifting, since the shift is what already localised it.
	const FDateTime Local = When + (FDateTime::Now() - FDateTime::UtcNow());
	return FText::AsDateTime(
		Local, EDateTimeStyle::Short, EDateTimeStyle::Short, FText::GetInvariantTimeZone());
}

FReply SUnrealCanvasMaximizedView::OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	return HandleOverlayKey(InKeyEvent);
}

FReply SUnrealCanvasMaximizedView::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	return HandleOverlayKey(InKeyEvent);
}

FReply SUnrealCanvasMaximizedView::HandleOverlayKey(const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();

	// Space because that is what opened it (the web UI's binding), Esc because that is what every
	// other overlay in the editor answers to. Supporting only one of the two guarantees half the
	// users press the other and conclude it is stuck.
	if (Key == EKeys::Escape || Key == EKeys::SpaceBar)
	{
		OnClose.ExecuteIfBound();
		return FReply::Handled();
	}

	if (Versions.Num() > 1 && (Key == EKeys::Left || Key == EKeys::Right))
	{
		const int32 Delta = (Key == EKeys::Right) ? 1 : -1;
		const int32 Next = FMath::Clamp(SelectedIndex + Delta, 0, Versions.Num() - 1);
		if (Next != SelectedIndex)
		{
			ShowVersion(Next);
		}
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

#undef LOCTEXT_NAMESPACE
