// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasSubcanvasGrid.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"
#include "UnrealCanvasContainerDisplay.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasResultPresentation.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasSubcanvasGrid"

namespace
{
	/** Gap between cells and inset around the whole grid, in pixels, per depth. The web shrinks both for
	 *  a mini-grid, because at cell-in-a-cell size a 3px gap is most of the cell. */
	float GapForDepth(int32 Depth) { return Depth == 0 ? 3.f : 1.f; }
	float InsetForDepth(int32 Depth) { return Depth == 0 ? 4.f : 1.f; }

	/** Letter size for a cell with nothing to draw. Floors at 7 so a depth-2 cell's letter is still a
	 *  letter rather than a smudge. */
	float PlaceholderFontSize(int32 Depth)
	{
		return Depth == 0 ? 11.f : FMath::Max(7.f, 11.f - Depth * 2.f);
	}
}

void SUnrealCanvasSubcanvasGrid::Construct(const FArguments& InArgs, const FString& InChildCanvasId)
{
	const int32 Depth = InArgs._Depth;

	// Reads documents, never fetches one: this runs inside a body build, and a body build must not
	// block a frame on HTTP. Anything absent comes back as an id to ask for.
	FUnrealCanvasBoardDocCache& DocCache = FUnrealCanvasBoardDocCache::Get();
	auto Lookup = [&DocCache](const FString& CanvasId) -> TSharedPtr<FJsonObject>
	{
		const TSharedPtr<FUnrealCanvasBoardDoc> Doc = DocCache.Find(CanvasId);
		return Doc.IsValid() && Doc->IsLoaded() ? Doc->GetRoot() : nullptr;
	};

	// Null until the manifest lands, and that is a real state on the first canvas opened in a session:
	// the ranking then keeps a handful of bundle cells it would otherwise exclude. A few spare tiles for
	// one rebuild, rather than an empty grid or a blocking fetch.
	const FUnrealCanvasManifestCache& Manifests = FUnrealCanvasManifestCache::Get();
	const FUnrealCanvasNodeKindManifest* Manifest = Manifests.IsLoaded() ? &Manifests.GetManifest() : nullptr;

	const UnrealCanvasContainerDisplay::FGridResolution Grid = UnrealCanvasContainerDisplay::ResolveGrid(
		InChildCanvasId, UnrealCanvasContainerDisplay::FCanvasLookup(Lookup), Manifest, Depth);

	// Every id at once, not one per rebuild. Six cells can each be a container needing a different
	// document, and answering one at a time would take six rebuilds to settle a grid that is on screen
	// now. The host owns the de-duplication -- it is the one that knows what it has already asked for.
	for (const FString& MissingCanvasId : Grid.MissingCanvasIds)
	{
		InArgs._OnCanvasNeeded.ExecuteIfBound(MissingCanvasId);
	}

	CellCount = Grid.Cells.Num();

	if (CellCount == 0)
	{
		// A nested grid draws NOTHING when it is empty, and that is deliberate rather than lazy: its
		// caller only reaches here because the cell had no image, so the cell falls back to its letter --
		// which is a better report than an "empty" label at 8px inside another node's tile.
		if (Depth > 0)
		{
			ChildSlot[SNullWidget::NullWidget];
			return;
		}

		ChildSlot
		[
			SNew(STextBlock)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.SubcanvasGridEmpty")))
			.Text(InArgs._EmptyLabel.IsEmpty() ? LOCTEXT("EmptySubcanvas", "Empty subcanvas") : InArgs._EmptyLabel)
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AutoWrapText(true)
			.Justification(ETextJustify::Center)
		];
		return;
	}

	const FVector2f BodySize = InArgs._BodySize;
	const float Aspect = BodySize.Y > 0.f ? BodySize.X / BodySize.Y : 1.f;
	const FIntPoint Layout = UnrealCanvasContainerDisplay::ChooseGridLayout(CellCount, Aspect);

	// A cell's share of the box, which is the size its preview should decode for -- the whole reason
	// BodySize is passed in. Floored at 1 so a node collapsed to nothing still asks for a real mip.
	const float CellWidth = FMath::Max(1.f, BodySize.X / static_cast<float>(Layout.X));
	const float CellHeight = FMath::Max(1.f, BodySize.Y / static_cast<float>(Layout.Y));
	const int32 CellDim = FMath::Max(1, FMath::RoundToInt(FMath::Max(CellWidth, CellHeight)));

	const float Gap = GapForDepth(Depth);
	const float Inset = InsetForDepth(Depth);

	const TSharedRef<SGridPanel> Panel = SNew(SGridPanel);
	for (int32 Column = 0; Column < Layout.X; ++Column)
	{
		Panel->SetColumnFill(Column, 1.f);
	}
	for (int32 Row = 0; Row < Layout.Y; ++Row)
	{
		Panel->SetRowFill(Row, 1.f);
	}

	const FUnrealCanvasResultCache& Cache = FUnrealCanvasResultCache::Get();

	for (int32 Index = 0; Index < CellCount; ++Index)
	{
		const UnrealCanvasContainerDisplay::FGridCell& Cell = Grid.Cells[Index];

		// The same chain the node body and the face tiles use, so a cell can never disagree with the
		// full-size view of the same result about what it contains. Resolved against the canvas that
		// HOLDS the display node -- for a wired container that is not the canvas the cell lives in, and
		// the result cache is keyed by (canvas, node, version).
		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(Cell.DisplayNode, Cell.DisplayCanvasId, Cache);

		FUnrealCanvasPreviewContext Context =
			FUnrealCanvasPreviewContext::FromNodeResult(Result, Cell.DisplayCanvasId, Cell.DisplayNodeId);
		Context.DesiredMaxDim = CellDim;
		Context.LiveMediaBonus = InArgs._LiveMediaBonus;
		// A summary grid is a summary: a cell shows a picture of the result, never the result running.
		// Six decoders inside one node body -- times the nesting -- is exactly the cost the live-media
		// pool exists to prevent, and it buys nothing at thirty pixels; the web's cell resolves an image
		// URL for the same reason and never mounts a video. Leaving liveness merely *off* was not
		// enough, because a video tile opens its file to show a first frame whether or not it may play,
		// and the ones that cannot decode printed "cannot decode video" across their neighbours.
		// Navigation stays off as well: a cell is read by clicking into the canvas, not scrubbed in place.
		Context.bStillOnly = true;

		TSharedPtr<SWidget> Content = UnrealCanvasResultPresentation::Present(Context, Result).Widget;

		if (!Content.IsValid() && !Cell.NestedCanvasId.IsEmpty())
		{
			// No image of its own and a canvas underneath: draw a miniature of this same grid, so the
			// cell reads as "many things inside" rather than as one empty thing. Built first and then
			// asked how many cells it found -- an empty mini-grid is worse than the letter it replaces.
			const TSharedRef<SUnrealCanvasSubcanvasGrid> Nested =
				SNew(SUnrealCanvasSubcanvasGrid, Cell.NestedCanvasId)
				.BodySize(FVector2f(CellWidth, CellHeight))
				.Depth(Depth + 1)
				.LiveMediaBonus(InArgs._LiveMediaBonus)
				.OnCanvasNeeded(InArgs._OnCanvasNeeded);

			if (Nested->GetCellCount() > 0)
			{
				Content = Nested;
			}
		}

		if (!Content.IsValid())
		{
			// Centred rather than filled: the letter is a marker, not the cell's content, and a stretched
			// glyph would read as a rendering fault.
			Content = SNew(SBox)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					MakePlaceholder(Cell.Node, Manifest, Depth)
				];
		}

		Panel->AddSlot(Index % Layout.X, Index / Layout.X)
		.Padding(Gap * 0.5f)
		[
			SNew(SBorder)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.SubcanvasGridCell")))
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(0.f)
			// Per cell, not just around the grid. A cell's content is sized to fill it, so anything that
			// wants more room -- a status line at a font size the cell cannot hold, a letter in a
			// two-pixel tile -- paints over the neighbouring cells and reads as a rendering fault. The
			// web's cell div carries `overflow: hidden` for exactly this.
			.Clipping(EWidgetClipping::ClipToBounds)
			[
				Content.ToSharedRef()
			]
		];
	}

	ChildSlot
	[
		SNew(SBox)
		// The tag rides the box rather than the panel so `under(tag(UnrealCanvas.SubcanvasGrid))` keeps meaning
		// "inside this grid", and so a harness measuring the grid measures the box it was given.
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.SubcanvasGrid")))
		.Padding(FMath::Max(0.f, Inset - Gap * 0.5f))
		[
			Panel
		]
	];

	// Cells are laid out to fill, so an over-tight node would otherwise paint them over its own pins.
	// Same rule, same reason, as SUnrealCanvasFacePanel.
	SetClipping(EWidgetClipping::ClipToBounds);
}

TSharedRef<SWidget> SUnrealCanvasSubcanvasGrid::MakePlaceholder(
	const TSharedPtr<FJsonObject>& NodeJson,
	const FUnrealCanvasNodeKindManifest* Manifest,
	int32 Depth) const
{
	// The node's initial, in its kind's colour -- enough to tell two blank cells apart, which is the
	// whole job. Read from the manifest, so no kind is named here.
	// Read straight off the object rather than through UnrealCanvasClient's reader, which is private to that
	// module. Two optional strings is not worth widening its public surface for.
	FString Name;
	FString KindName;
	if (NodeJson.IsValid())
	{
		NodeJson->TryGetStringField(TEXT("name"), Name);
		NodeJson->TryGetStringField(TEXT("kind"), KindName);
	}

	FString Letter = TEXT("?");
	if (!Name.IsEmpty())
	{
		Letter = Name.Left(1).ToUpper();
	}

	FLinearColor Color = FLinearColor(0.53f, 0.53f, 0.53f);
	if (Manifest && !KindName.IsEmpty())
	{
		if (const FUnrealCanvasNodeKind* Kind = Manifest->FindKind(FName(*KindName)))
		{
			Color = Kind->Color;
		}
	}

	FSlateFontInfo Font = FAppStyle::GetFontStyle("BoldFont");
	Font.Size = FMath::RoundToInt(PlaceholderFontSize(Depth));

	return SNew(STextBlock)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.SubcanvasGridCellEmpty")))
		.Text(FText::FromString(Letter))
		.Font(Font)
		.ColorAndOpacity(FSlateColor(Color));
}

#undef LOCTEXT_NAMESPACE
