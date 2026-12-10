// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasFace.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Layout/SBox.h"
#include "SUnrealCanvasFacePanel.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasFace"

void SUnrealCanvasFace::Construct(const FArguments& InArgs, const FUnrealCanvasFace& InFace)
{
	Face = InFace;

	Tiles = MakeShared<FUnrealCanvasFaceTileBuilder>(
		Face, InArgs._BodySize, InArgs._ParentDoc, InArgs._ParentNodeId);
	Tiles->SetLiveMediaBonus(InArgs._LiveMediaBonus);

	// A face on a node body is the node, so its Generate button runs. The designer, which builds the
	// same tiles, leaves this off -- see SetRunEnabled.
	Tiles->SetRunEnabled(true);

	Tiles->SetOnEdited(FSimpleDelegate::CreateSP(this, &SUnrealCanvasFace::RequestRebuild));

	// Built BEFORE the fetch, not after. The shape of a face is knowable without the child canvas, so
	// there is no reason to make the user wait on the network to see it -- and a face that pops into
	// existence at full size once the network answers reads as a glitch. It also means ChildSlot is
	// already valid when Request calls back synchronously on a cache hit, which it does for every tile
	// after the first face on a canvas.
	RebuildContent();

	if (!Face.ChildCanvasId.IsEmpty())
	{
		TWeakPtr<SUnrealCanvasFace> WeakSelf = SharedThis(this);
		FUnrealCanvasBoardDocCache::Get().Request(Face.ChildCanvasId,
			[WeakSelf](TSharedPtr<FUnrealCanvasBoardDoc> Doc)
			{
				if (const TSharedPtr<SUnrealCanvasFace> Self = WeakSelf.Pin())
				{
					Self->Tiles->SetChildDoc(Doc);
					Self->RebuildContent();
				}
			});
	}
}

void SUnrealCanvasFace::RequestRebuild()
{
	if (bRebuildQueued)
	{
		return;
	}

	bRebuildQueued = true;
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SUnrealCanvasFace::RebuildOnTick));
}

EActiveTimerReturnType SUnrealCanvasFace::RebuildOnTick(double InCurrentTime, float InDeltaTime)
{
	bRebuildQueued = false;
	RebuildContent();
	return EActiveTimerReturnType::Stop;
}

void SUnrealCanvasFace::RebuildContent()
{
	if (!Face.Layout.IsValid())
	{
		ChildSlot[SNullWidget::NullWidget];
		return;
	}

	// The tree is flattened here and never walked again: every leaf becomes one child of the panel,
	// keyed the way the solver keys its rects, and the panel does the placing. Depth, direction and
	// weight are the solver's business -- this widget's only job is turning a leaf into a tile.
	TArray<FUnrealCanvasFaceTileRef> Refs;
	Face.Layout->CollectLeafRefs(Refs);

	const TSharedRef<SUnrealCanvasFacePanel> Panel = SNew(SUnrealCanvasFacePanel, Face).Gap(UnrealCanvasFace::TileGap);
	for (const FUnrealCanvasFaceTileRef& Ref : Refs)
	{
		Panel->AddLeaf(Ref.Key(), Tiles->MakeLeafWidget(Ref));
	}

	ChildSlot
	[
		// The tag rides an SBox rather than the panel so it is the whole face's box that the harness
		// measures, and so `under(tag(UnrealCanvas.Face))` keeps meaning "inside this face".
		SNew(SBox)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Face")))
		[
			Panel
		]
	];
}

#undef LOCTEXT_NAMESPACE
