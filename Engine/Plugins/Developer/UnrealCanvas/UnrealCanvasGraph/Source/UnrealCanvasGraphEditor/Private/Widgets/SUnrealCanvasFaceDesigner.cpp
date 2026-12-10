// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasFaceDesigner.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "SUnrealCanvasFaceDesignSlot.h"
#include "SUnrealCanvasFaceDividerGrip.h"
#include "SUnrealCanvasFacePanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasFaceDesigner"

namespace
{
	/** Stage box when the node's document does not say how big the node is. */
	const FVector2f DefaultStageSize(320.f, 240.f);

	/** A palette chip. Big enough to recognise the tile, small enough that a face's worth of them fit. */
	const FVector2f ChipSize(132.f, 88.f);

	/** How far past the 8px seam a grip's hit area reaches on each side. A grip you have to hit within
	 *  8px is a grip you miss; the web's is a 8px flex item with the same problem, solved there by the
	 *  browser's own generous cursor slop. */
	constexpr float GripInflate = 3.f;

	/** Every point on the stage backdrop should resolve to a face edge -- there is no "middle of the
	 *  face" that should refuse a drop, whereas the middle of a TILE is exactly that. */
	constexpr float FaceDropBand = 0.5f;

	/**
	 * Name AND id prefix, always.
	 *
	 * Names are not unique and are not close to unique: this storage holds eight canvases called
	 * "Graph", and the mtimes that would break the tie render identically. A picker keyed on the name
	 * alone cannot be operated -- not by a person and not by the test harness, which is the same
	 * observation the canvas browser's own flow schema had to write down.
	 */
	FString CanvasLabel(const FUnrealCanvasBoardListItem& Item)
	{
		return FString::Printf(TEXT("%s  ·  %s"), *Item.Name, *Item.CanvasId.Left(8));
	}

	const TCHAR* EdgeName(EUnrealCanvasFaceDropEdge Edge)
	{
		switch (Edge)
		{
		case EUnrealCanvasFaceDropEdge::Left:   return TEXT("left");
		case EUnrealCanvasFaceDropEdge::Right:  return TEXT("right");
		case EUnrealCanvasFaceDropEdge::Top:    return TEXT("top");
		default:                          return TEXT("bottom");
		}
	}
}

void SUnrealCanvasFaceDesigner::Construct(const FArguments& InArgs)
{
	StatusText = LOCTEXT("Connecting", "Connecting to the server…");
	FaceSummary = FText::GetEmpty();
	LayoutJson = FText::GetEmpty();

	ChildSlot
	[
		SNew(SVerticalBox)

		// ── Sources ──────────────────────────────────────────────────────────
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 6.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("CanvasLabel", "Canvas"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]

			+ SHorizontalBox::Slot()
			.FillWidth(0.4f)
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 12.f, 0.f)
			[
				SAssignNew(CanvasPicker, SComboBox<FCanvasPtr>)
				.OptionsSource(&Canvases)
				.OnSelectionChanged(this, &SUnrealCanvasFaceDesigner::OnCanvasChosen)
				.OnGenerateWidget_Lambda([](FCanvasPtr Item)
				{
					return SNew(STextBlock)
						.Text(FText::FromString(Item.IsValid() ? CanvasLabel(*Item) : FString()));
				})
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.CanvasPicker")))
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return ChosenCanvas.IsValid()
							? FText::FromString(CanvasLabel(*ChosenCanvas))
							: LOCTEXT("PickCanvas", "Pick a canvas…");
					})
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 6.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("FaceLabel", "Face"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]

			+ SHorizontalBox::Slot()
			.FillWidth(0.4f)
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 12.f, 0.f)
			[
				SAssignNew(NodePicker, SComboBox<FNodeChoicePtr>)
				.OptionsSource(&FaceNodes)
				.OnSelectionChanged(this, &SUnrealCanvasFaceDesigner::OnFaceNodeChosen)
				.OnGenerateWidget_Lambda([](FNodeChoicePtr Item)
				{
					return SNew(STextBlock).Text(FText::FromString(Item.IsValid() ? Item->Label : FString()));
				})
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.NodePicker")))
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return ChosenNode.IsValid()
							? FText::FromString(ChosenNode->Label)
							: LOCTEXT("PickFace", "Pick a workflow node…");
					})
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.Text(LOCTEXT("Refresh", "Refresh"))
				.ToolTipText(LOCTEXT("RefreshTip", "Re-read the canvas list from the server."))
				.OnClicked_Lambda([this]() { RefreshCanvasList(); return FReply::Handled(); })
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Refresh")))
			]
		]

		// ── Edit bar ─────────────────────────────────────────────────────────
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 0.f, 4.f, 4.f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("Undo", "Undo"))
				.IsEnabled_Lambda([this]() { return CanUndo(); })
				.OnClicked_Lambda([this]() { Undo(); return FReply::Handled(); })
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Undo")))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("Redo", "Redo"))
				.IsEnabled_Lambda([this]() { return CanRedo(); })
				.OnClicked_Lambda([this]() { Redo(); return FReply::Handled(); })
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Redo")))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 16.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("Revert", "Revert"))
				.ToolTipText(LOCTEXT("RevertTip", "Back to the layout as stored in the canvas."))
				.IsEnabled_Lambda([this]() { return History.Num() > 1; })
				.OnClicked_Lambda([this]() { Revert(); return FReply::Handled(); })
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Revert")))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("StageLabel", "Node box"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(70.f)
				[
					SNew(SSpinBox<float>)
					.MinValue(80.f).MaxValue(2048.f).MinSliderValue(80.f).MaxSliderValue(1600.f).Delta(1.f)
					.Value_Lambda([this]() { return StageSize.X; })
					.OnValueChanged_Lambda([this](float V) { StageSize.X = V; })
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.StageWidth")))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 16.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(70.f)
				[
					SNew(SSpinBox<float>)
					.MinValue(80.f).MaxValue(2048.f).MinSliderValue(80.f).MaxSliderValue(1600.f).Delta(1.f)
					.Value_Lambda([this]() { return StageSize.Y; })
					.OnValueChanged_Lambda([this](float V) { StageSize.Y = V; })
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.StageHeight")))
				]
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return FaceSummary; })
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Summary")))
			]
		]

		// ── Palette | stage | stored form ────────────────────────────────────
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SNew(SSplitter)

			+ SSplitter::Slot()
			.Value(0.2f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
				.Padding(4.f)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Palette")))
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SAssignNew(PaletteBox, SVerticalBox)
					]
				]
			]

			+ SSplitter::Slot()
			.Value(0.55f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Stage")))
				[
					// Real nodes are big -- the face below is authored at 809x1049 -- and a stage that
					// overflowed its pane would be clipped rather than shown, which in a designer means the
					// author cannot see what they are arranging. Scaled DOWN only: a face shown larger than
					// its node would flatter every tile, and judging tile size is the point. Slate's
					// geometry carries the scale, so drops and divider drags convert through it untouched
					// and the model still works in the node's own pixels.
					SNew(SScaleBox)
					.Stretch(EStretch::ScaleToFit)
					.StretchDirection(EStretchDirection::DownOnly)
					[
						SAssignNew(StageBox, SBox)
						.WidthOverride_Lambda([this]() { return FOptionalSize(StageSize.X); })
						.HeightOverride_Lambda([this]() { return FOptionalSize(StageSize.Y); })
						[
							// The backdrop is the same slot class the tiles use, with a 0.5 band so every
							// point on it names an edge. That is what makes "drop against the face" and
							// "drop against a tile" one code path instead of two that disagree about corners.
							SNew(SUnrealCanvasFaceDesignSlot)
							.IsFace(true)
							.DropBand(FaceDropBand)
							.OnTileDropped(this, &SUnrealCanvasFaceDesigner::HandleDrop)
							.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.StageDrop")))
							[
								SNew(SBorder)
								.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
								.Padding(0.f)
								[
									SAssignNew(StageHost, SBox)
								]
							]
						]
					]
				]
			]

			+ SSplitter::Slot()
			.Value(0.25f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("StoredForm", "Stored form (params.faceLayout)"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				.Padding(4.f, 0.f, 4.f, 4.f)
				[
					SNew(SMultiLineEditableTextBox)
					.IsReadOnly(true)
					.Text_Lambda([this]() { return LayoutJson; })
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Json")))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(4.f, 0.f, 4.f, 4.f)
				[
					// Said out loud rather than implied by a greyed-out Save button: this surface exists to
					// answer an authoring-approach question, and a save path it does not have is the one
					// thing a reader would otherwise assume.
					SNew(STextBlock)
					.Text(LOCTEXT("NoSave", "Mock: nothing is written back. Writing needs PUT /api/canvas/{id} (Phase R)."))
					.AutoWrapText(true)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
		]

		// ── Status ───────────────────────────────────────────────────────────
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return StatusText; })
			.AutoWrapText(true)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.Status")))
		]
	];

	RefreshCanvasList();
}

// ── Sources ──────────────────────────────────────────────────────────────────

void SUnrealCanvasFaceDesigner::RefreshCanvasList()
{
	if (bBusy)
	{
		return;
	}
	bBusy = true;
	StatusText = LOCTEXT("Loading", "Reading the canvas list…");

	TWeakPtr<SUnrealCanvasFaceDesigner> WeakSelf = SharedThis(this);
	FUnrealCanvasServerClient::Get().FetchCanvasList(
		[WeakSelf](bool bSuccess, TArray<FUnrealCanvasBoardListItem>&& Items, const FText& Error)
		{
			TSharedPtr<SUnrealCanvasFaceDesigner> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}
			Self->bBusy = false;

			if (!bSuccess)
			{
				Self->StatusText = Error;
				return;
			}

			Self->Canvases.Reset();
			for (FUnrealCanvasBoardListItem& Item : Items)
			{
				Self->Canvases.Add(MakeShared<FUnrealCanvasBoardListItem>(MoveTemp(Item)));
			}

			// Newest first, and an unset mtime sorts to the BOTTOM rather than to 1970 -- a canvas whose
			// timestamp could not be read is not the oldest one, it is one we know nothing about.
			Self->Canvases.Sort([](const FCanvasPtr& A, const FCanvasPtr& B)
			{
				return A->UpdatedAtMs.Get(0) > B->UpdatedAtMs.Get(0);
			});

			if (Self->CanvasPicker.IsValid())
			{
				Self->CanvasPicker->RefreshOptions();
			}

			Self->StatusText = FText::Format(
				LOCTEXT("CanvasCount", "{0} canvas(es). Pick one, then a workflow node on it."),
				FText::AsNumber(Self->Canvases.Num()));
		});
}

void SUnrealCanvasFaceDesigner::OnCanvasChosen(FCanvasPtr Canvas, ESelectInfo::Type SelectInfo)
{
	if (!Canvas.IsValid())
	{
		return;
	}

	ChosenCanvas = Canvas;
	ChosenNode.Reset();
	FaceNodes.Reset();
	ParentDoc.Reset();
	Face = FUnrealCanvasFace();
	Tiles.Reset();
	History.Reset();
	HistoryCursor = INDEX_NONE;

	if (StageHost.IsValid())
	{
		StageHost->SetContent(SNullWidget::NullWidget);
	}
	if (PaletteBox.IsValid())
	{
		PaletteBox->ClearChildren();
	}
	RefreshJson();

	StatusText = FText::Format(LOCTEXT("OpeningCanvas", "Opening '{0}'…"), FText::FromString(Canvas->Name));

	TWeakPtr<SUnrealCanvasFaceDesigner> WeakSelf = SharedThis(this);
	const FString CanvasId = Canvas->CanvasId;

	FUnrealCanvasBoardDocCache::Get().Request(CanvasId,
		[WeakSelf, CanvasId](TSharedPtr<FUnrealCanvasBoardDoc> Doc)
		{
			TSharedPtr<SUnrealCanvasFaceDesigner> Self = WeakSelf.Pin();
			if (!Self.IsValid() || !Self->ChosenCanvas.IsValid() || Self->ChosenCanvas->CanvasId != CanvasId)
			{
				// A slower fetch landing after the user moved on must not repopulate the picker behind them.
				return;
			}

			if (!Doc.IsValid())
			{
				Self->StatusText = LOCTEXT("OpenFailed", "Could not open that canvas — see the log.");
				return;
			}

			Self->ParentDoc = Doc;
			Self->CollectFaceNodes();
		});
}

void SUnrealCanvasFaceDesigner::CollectFaceNodes()
{
	FaceNodes.Reset();

	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	if (ParentDoc.IsValid() && ParentDoc->GetRoot().IsValid())
	{
		ParentDoc->GetRoot()->TryGetArrayField(TEXT("nodes"), Nodes);
	}

	if (Nodes)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Nodes)
		{
			const TSharedPtr<FJsonObject>* NodeJson = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(NodeJson) || !NodeJson)
			{
				continue;
			}

			// The document decides, not the kind. Any node that grows a face shows up here with no change,
			// which is the same rule the node body renders by.
			const FUnrealCanvasFace NodeFace = FUnrealCanvasFace::FromNodeJson(*NodeJson);
			if (!NodeFace.IsValid())
			{
				continue;
			}

			FString NodeId;
			(*NodeJson)->TryGetStringField(TEXT("id"), NodeId);
			if (NodeId.IsEmpty())
			{
				continue;
			}

			FString Name;
			(*NodeJson)->TryGetStringField(TEXT("name"), Name);

			double Width = 0.0;
			double Height = 0.0;
			(*NodeJson)->TryGetNumberField(TEXT("width"), Width);
			(*NodeJson)->TryGetNumberField(TEXT("height"), Height);

			TArray<FUnrealCanvasFaceTileRef> Leaves;
			NodeFace.Layout->CollectLeafRefs(Leaves);

			FNodeChoicePtr Choice = MakeShared<FUnrealCanvasFaceNodeChoice>();
			Choice->NodeId = NodeId;
			Choice->Label = FString::Printf(TEXT("%s (%d tile%s)"),
				Name.IsEmpty() ? *NodeId : *Name, Leaves.Num(), Leaves.Num() == 1 ? TEXT("") : TEXT("s"));
			Choice->NodeSize = FVector2f(static_cast<float>(Width), static_cast<float>(Height));

			FaceNodes.Add(Choice);
		}
	}

	if (NodePicker.IsValid())
	{
		NodePicker->RefreshOptions();
	}

	if (FaceNodes.Num() == 0)
	{
		StatusText = LOCTEXT("NoFaces", "That canvas has no workflow node with a face on it.");
		return;
	}

	StatusText = FText::Format(LOCTEXT("FaceCount", "{0} face(s) on this canvas."), FText::AsNumber(FaceNodes.Num()));

	// One face is not a choice, so do not make the user make it.
	if (FaceNodes.Num() == 1 && NodePicker.IsValid())
	{
		NodePicker->SetSelectedItem(FaceNodes[0]);
	}
}

void SUnrealCanvasFaceDesigner::OnFaceNodeChosen(FNodeChoicePtr Choice, ESelectInfo::Type SelectInfo)
{
	if (Choice.IsValid())
	{
		LoadFace(Choice);
	}
}

void SUnrealCanvasFaceDesigner::LoadFace(const FNodeChoicePtr& Choice)
{
	ChosenNode = Choice;

	const TSharedPtr<FJsonObject> NodeJson = ParentDoc.IsValid() ? ParentDoc->FindNodeById(Choice->NodeId) : nullptr;
	if (!NodeJson.IsValid())
	{
		StatusText = LOCTEXT("NodeGone", "That node is no longer in the document.");
		return;
	}

	Face = FUnrealCanvasFace::FromNodeJson(NodeJson);

	StageSize = (Choice->NodeSize.X > 0.f && Choice->NodeSize.Y > 0.f) ? Choice->NodeSize : DefaultStageSize;

	History.Reset();
	History.Add(Face.Layout);
	HistoryCursor = 0;

	// Rebuild first, fetch second: the shape of a face is knowable without the child canvas, and a face
	// that pops into existence once the network answers reads as a glitch. Same order as SUnrealCanvasFace.
	RebuildStage();
	RebuildPalette();
	RefreshJson();

	if (!Face.ChildCanvasId.IsEmpty())
	{
		TWeakPtr<SUnrealCanvasFaceDesigner> WeakSelf = SharedThis(this);
		const FString ChildId = Face.ChildCanvasId;

		FUnrealCanvasBoardDocCache::Get().Request(ChildId,
			[WeakSelf, ChildId](TSharedPtr<FUnrealCanvasBoardDoc> Doc)
			{
				TSharedPtr<SUnrealCanvasFaceDesigner> Self = WeakSelf.Pin();
				if (Self.IsValid() && Self->Face.ChildCanvasId == ChildId)
				{
					Self->RebuildStage();
					Self->RebuildPalette();
				}
			});
	}
}

// ── Rebuilds ─────────────────────────────────────────────────────────────────

FText SUnrealCanvasFaceDesigner::LabelFor(const FUnrealCanvasFaceTileRef& Ref) const
{
	const FString Name = Tiles.IsValid() ? Tiles->DisplayNameFor(Ref) : FString();
	return FText::FromString(Name.IsEmpty() ? Ref.Key() : Name);
}

TSharedRef<SWidget> SUnrealCanvasFaceDesigner::MakeStageTile(const FUnrealCanvasFaceTileRef& Ref)
{
	return SNew(SUnrealCanvasFaceDesignSlot)
		.Ref(Ref)
		.IsOnFace(true)
		.Label(LabelFor(Ref))
		.OnTileDropped(this, &SUnrealCanvasFaceDesigner::HandleDrop)
		.OnTileRemoved(this, &SUnrealCanvasFaceDesigner::HandleRemove)
		.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.FaceDesigner.Tile.%s"), *Ref.Key())))
		[
			Tiles.IsValid() ? Tiles->MakeLeafWidget(Ref) : SNullWidget::NullWidget
		];
}

void SUnrealCanvasFaceDesigner::RebuildStage()
{
	if (!StageHost.IsValid() || !ChosenNode.IsValid())
	{
		return;
	}

	// Rebuilt rather than kept, so tile previews are sized for the stage the author is actually looking
	// at. The child document comes from the cache rather than a second fetch -- it is already in hand by
	// the time anything but the first rebuild runs.
	Tiles = MakeShared<FUnrealCanvasFaceTileBuilder>(Face, StageSize, ParentDoc, ChosenNode->NodeId);
	Tiles->SetChildDoc(FUnrealCanvasBoardDocCache::Get().Find(Face.ChildCanvasId));

	TArray<FUnrealCanvasFaceTileRef> Leaves;
	if (Face.Layout.IsValid())
	{
		Face.Layout->CollectLeafRefs(Leaves);
	}

	if (Leaves.Num() == 0)
	{
		StagePanel.Reset();
		StageHost->SetContent(
			SNew(STextBlock)
			.Text(LOCTEXT("EmptyFace", "Empty face — drag a tile in from the palette."))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Justification(ETextJustify::Center)
			.AutoWrapText(true));

		FaceSummary = LOCTEXT("SummaryEmpty", "0 tiles · 0 seams");
		return;
	}

	const TSharedRef<SUnrealCanvasFacePanel> Panel = SNew(SUnrealCanvasFacePanel, Face).Gap(UnrealCanvasFace::TileGap);
	for (const FUnrealCanvasFaceTileRef& Ref : Leaves)
	{
		Panel->AddLeaf(Ref.Key(), MakeStageTile(Ref));
	}

	// Divider COUNT, order and adjustability are structural -- they fall out of the tree, not out of the
	// size -- so the grips can be enumerated here while the panel keeps solving their geometry against
	// whatever it is actually given. That is what lets the node box spinners reflow the face live
	// without rebuilding a single widget.
	const FUnrealCanvasFaceArrangement Probe = Face.SolveArrangement(StageSize.X, StageSize.Y, UnrealCanvasFace::TileGap);

	int32 Adjustable = 0;
	for (int32 Index = 0; Index < Probe.Dividers.Num(); ++Index)
	{
		if (!Probe.Dividers[Index].bAdjustable)
		{
			// A seam next to a fixed tile has no weight to shift, and the tile's own authored px already
			// pins that edge. The web draws an inert spacer there for the same reason.
			continue;
		}
		++Adjustable;

		Panel->AddDivider(Index,
			SNew(SUnrealCanvasFaceDividerGrip)
			.DividerIndex(Index)
			.Axis(Probe.Dividers[Index].Axis)
			.Thickness(UnrealCanvasFace::TileGap)
			.OnDragBegin(this, &SUnrealCanvasFaceDesigner::HandleGripBegin)
			.OnDragMove(this, &SUnrealCanvasFaceDesigner::HandleGripMove)
			.OnDragEnd(this, &SUnrealCanvasFaceDesigner::HandleGripEnd)
			.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.FaceDesigner.Grip.%d"), Index))),
			GripInflate);
	}

	StagePanel = Panel;
	StageHost->SetContent(Panel);

	FaceSummary = FText::Format(
		LOCTEXT("SummaryFmt", "{0} tiles · {1} seams ({2} draggable)"),
		FText::AsNumber(Leaves.Num()), FText::AsNumber(Probe.Dividers.Num()), FText::AsNumber(Adjustable));
}

void SUnrealCanvasFaceDesigner::RebuildPalette()
{
	if (!PaletteBox.IsValid())
	{
		return;
	}
	PaletteBox->ClearChildren();

	TArray<FUnrealCanvasFaceTileRef> Owned;
	for (const FUnrealCanvasFaceTile& Tile : Face.Tiles)
	{
		Tile.CollectOwnedRefs(Owned);
	}
	for (const FString& PinId : Face.PreviewPinIds)
	{
		Owned.Add(FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Preview, PinId });
	}

	TArray<FUnrealCanvasFaceTileRef> Placed;
	if (Face.Layout.IsValid())
	{
		Face.Layout->CollectLeafRefs(Placed);
	}

	int32 Offered = 0;
	for (const FUnrealCanvasFaceTileRef& Ref : Owned)
	{
		const bool bAlreadyOn = Placed.ContainsByPredicate([&Ref](const FUnrealCanvasFaceTileRef& P)
		{
			return UnrealCanvasFaceEdits::RefsEqual(P, Ref);
		});
		if (bAlreadyOn)
		{
			continue;
		}
		++Offered;

		// An entry with no `gridPosition` is exposed-but-not-shown, and placing it in a real designer
		// would have to write that membership marker too. The mock edits the layout tree only, so it says
		// so on the chip rather than quietly producing a layout the runtime face would filter back out.
		const FUnrealCanvasFaceTile* Entry = (Ref.Kind == EUnrealCanvasFaceRefKind::Preview) ? nullptr : Face.FindTile(Ref.Id);
		const bool bNeedsMembership = Entry && !Entry->bPlaced;

		PaletteBox->AddSlot()
		.AutoHeight()
		.Padding(2.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SBox)
				.WidthOverride(ChipSize.X)
				.HeightOverride(ChipSize.Y)
				[
					SNew(SUnrealCanvasFaceDesignSlot)
					.Ref(Ref)
					.IsOnFace(false)
					.Label(LabelFor(Ref))
					.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.FaceDesigner.Chip.%s"), *Ref.Key())))
					[
						Tiles.IsValid() ? Tiles->MakeLeafWidget(Ref) : SNullWidget::NullWidget
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(LabelFor(Ref))
				.TextStyle(FAppStyle::Get(), "SmallText")
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.ToolTipText(bNeedsMembership
					? LOCTEXT("NeedsMembership", "This entry has no gridPosition. A real designer would write one when placing it; the mock only edits the layout tree.")
					: FText::FromString(Ref.Key()))
			]
		];
	}

	if (Offered == 0)
	{
		PaletteBox->AddSlot()
		.AutoHeight()
		.Padding(4.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("PaletteEmpty", "Every tile this face owns is placed."))
			.AutoWrapText(true)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}
}

void SUnrealCanvasFaceDesigner::RefreshJson()
{
	if (!ChosenNode.IsValid())
	{
		LayoutJson = FText::GetEmpty();
		return;
	}

	// Wrapped in the param that holds it, so what is on screen is the shape a save would write rather
	// than a fragment the reader has to place mentally. ToJson maps a null layout to JSON null, which is
	// the value that keeps an emptied face marked as authored -- so the wrapper is safe either way.
	const TSharedRef<FJsonObject> Wrapper = MakeShared<FJsonObject>();
	Wrapper->SetField(TEXT("faceLayout"), FUnrealCanvasFaceLayoutNode::ToJson(Face.Layout));

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Wrapper, Writer);

	LayoutJson = FText::FromString(Out);
}

// ── Edits ────────────────────────────────────────────────────────────────────

void SUnrealCanvasFaceDesigner::ApplyLayout(const TSharedPtr<FUnrealCanvasFaceLayoutNode>& NewLayout, bool bRebuildStage)
{
	if (UnrealCanvasFaceEdits::LayoutsEqual(NewLayout, Face.Layout))
	{
		// A drag that ended where it started, or an operation the model refused. Recording it would put a
		// no-op step in the undo stack, which is how undo stops meaning anything.
		return;
	}

	Face.Layout = NewLayout;

	if (History.IsValidIndex(HistoryCursor + 1))
	{
		History.SetNum(HistoryCursor + 1);
	}
	History.Add(NewLayout);
	HistoryCursor = History.Num() - 1;

	if (bRebuildStage)
	{
		RebuildStage();
		RebuildPalette();
	}
	else if (StagePanel.IsValid())
	{
		StagePanel->SetFace(Face);
	}

	RefreshJson();
}

void SUnrealCanvasFaceDesigner::HandleDrop(const FUnrealCanvasFaceDrop& Drop)
{
	const FUnrealCanvasFaceTileRef* Target = Drop.bOntoFace ? nullptr : &Drop.Target;

	// Move vs place is the drag source's answer, not a second look at the tree: a leaf already on the
	// face has to come off in the SAME operation it lands, or one drag records two undo steps and a
	// drop onto a former neighbour divides the face as it looked rather than as it will.
	const TSharedPtr<FUnrealCanvasFaceLayoutNode> Next = Drop.bDroppedWasOnFace
		? UnrealCanvasFaceEdits::MoveTile(Face.Layout, Drop.Dropped, Target, Drop.Edge)
		: UnrealCanvasFaceEdits::PlaceTile(Face.Layout, Target, Drop.Edge, Drop.Dropped);

	StatusText = FText::Format(
		LOCTEXT("Dropped", "{0} {1} onto the {2} of {3}."),
		LabelFor(Drop.Dropped),
		Drop.bDroppedWasOnFace ? LOCTEXT("Moved", "moved") : LOCTEXT("Placed", "placed"),
		FText::FromString(EdgeName(Drop.Edge)),
		Drop.bOntoFace ? LOCTEXT("TheFace", "the face") : LabelFor(Drop.Target));

	ApplyLayout(Next, /*bRebuildStage*/ true);
}

void SUnrealCanvasFaceDesigner::HandleRemove(const FUnrealCanvasFaceTileRef& Ref)
{
	StatusText = FText::Format(LOCTEXT("Removed", "{0} taken off the face."), LabelFor(Ref));
	ApplyLayout(UnrealCanvasFaceEdits::RemoveLeaf(Face.Layout, Ref), /*bRebuildStage*/ true);
}

void SUnrealCanvasFaceDesigner::HandleGripBegin(int32 DividerIndex, const FVector2f& AbsolutePos)
{
	Grip = FGripDrag();

	if (!StagePanel.IsValid())
	{
		return;
	}

	// The arrangement the panel is CURRENTLY showing, not a fresh solve at the authored size: the stage
	// box is resizable, so those are not always the same number, and a divider drag that converted
	// against the wrong extent would track the pointer at the wrong speed.
	const FGeometry Geometry = StagePanel->GetTickSpaceGeometry();
	const FUnrealCanvasFaceArrangement Arrangement = StagePanel->Arrange(FVector2f(Geometry.GetLocalSize()));
	if (!Arrangement.Dividers.IsValidIndex(DividerIndex))
	{
		return;
	}

	const FUnrealCanvasFaceDivider& Divider = Arrangement.Dividers[DividerIndex];

	Grip.bActive = true;
	Grip.Path = Divider.Path;
	Grip.ChildIndex = Divider.Index;
	Grip.Axis = Divider.Axis;
	Grip.Weights = Divider.Weights;
	Grip.SplitExtent = Divider.SplitExtent;
	Grip.StartLocal = Geometry.AbsoluteToLocal(AbsolutePos);
	Grip.BaseLayout = Face.Layout;
}

void SUnrealCanvasFaceDesigner::HandleGripMove(int32 DividerIndex, const FVector2f& AbsolutePos)
{
	if (!Grip.bActive || !StagePanel.IsValid())
	{
		return;
	}

	const FGeometry Geometry = StagePanel->GetTickSpaceGeometry();
	const FVector2f Local = Geometry.AbsoluteToLocal(AbsolutePos);
	const float Delta = (Grip.Axis == EUnrealCanvasFaceAxis::Row)
		? Local.X - Grip.StartLocal.X
		: Local.Y - Grip.StartLocal.Y;

	// Weights from the drag's START, never re-read from the live tree: re-reading compounds the
	// min-share clamp, and the pointer drifts off the grip as soon as a neighbour hits its floor.
	const TArray<float> Shifted =
		UnrealCanvasFaceEdits::DividerWeights(Grip.Weights, Grip.ChildIndex, Delta, Grip.SplitExtent);

	Grip.Preview = UnrealCanvasFaceEdits::SetWeightsAtPath(Grip.BaseLayout, Grip.Path, Shifted);

	// SetFace, not a rebuild: the leaves and the seams are the same ones, and rebuilding would destroy
	// the grip widget that is holding mouse capture -- the drag would end on its first pixel.
	FUnrealCanvasFace Preview = Face;
	Preview.Layout = Grip.Preview;
	StagePanel->SetFace(Preview);
}

void SUnrealCanvasFaceDesigner::HandleGripEnd(int32 DividerIndex)
{
	if (!Grip.bActive)
	{
		return;
	}

	const TSharedPtr<FUnrealCanvasFaceLayoutNode> Settled = Grip.Preview;
	Grip = FGripDrag();

	if (Settled.IsValid())
	{
		// One undo step for one drag, whatever the mouse did in between. The panel is already showing
		// this exact layout, so no rebuild -- ApplyLayout only has to record it.
		StatusText = LOCTEXT("Resized", "Divider moved.");
		ApplyLayout(Settled, /*bRebuildStage*/ false);
	}
}

// ── History ──────────────────────────────────────────────────────────────────

void SUnrealCanvasFaceDesigner::GoToHistory(int32 Cursor)
{
	if (!History.IsValidIndex(Cursor))
	{
		return;
	}

	HistoryCursor = Cursor;
	Face.Layout = History[Cursor];

	RebuildStage();
	RebuildPalette();
	RefreshJson();
}

void SUnrealCanvasFaceDesigner::Undo()
{
	if (CanUndo())
	{
		GoToHistory(HistoryCursor - 1);
		StatusText = FText::Format(LOCTEXT("UndoTo", "Undo — step {0} of {1}."),
			FText::AsNumber(HistoryCursor), FText::AsNumber(History.Num() - 1));
	}
}

void SUnrealCanvasFaceDesigner::Redo()
{
	if (CanRedo())
	{
		GoToHistory(HistoryCursor + 1);
		StatusText = FText::Format(LOCTEXT("RedoTo", "Redo — step {0} of {1}."),
			FText::AsNumber(HistoryCursor), FText::AsNumber(History.Num() - 1));
	}
}

void SUnrealCanvasFaceDesigner::Revert()
{
	if (History.Num() > 0)
	{
		// Recorded as a step rather than by throwing the stack away, so reverting is itself undoable.
		StatusText = LOCTEXT("Reverted", "Back to the stored layout.");
		ApplyLayout(History[0], /*bRebuildStage*/ true);
	}
}

FReply SUnrealCanvasFaceDesigner::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.IsControlDown())
	{
		if (InKeyEvent.GetKey() == EKeys::Z && !InKeyEvent.IsShiftDown())
		{
			Undo();
			return FReply::Handled();
		}
		if (InKeyEvent.GetKey() == EKeys::Y || (InKeyEvent.GetKey() == EKeys::Z && InKeyEvent.IsShiftDown()))
		{
			Redo();
			return FReply::Handled();
		}
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

#undef LOCTEXT_NAMESPACE
