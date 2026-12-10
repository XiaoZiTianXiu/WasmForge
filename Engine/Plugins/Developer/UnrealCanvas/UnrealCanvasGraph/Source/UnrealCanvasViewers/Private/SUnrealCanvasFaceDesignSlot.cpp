// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasFaceDesignSlot.h"

#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasFaceDesignSlot"

namespace
{
	/** Blue wash over the space the dropped tile will occupy. */
	const FLinearColor DropBandColour(0.16f, 0.55f, 0.95f, 0.38f);

	/** Same blue, opaque, for the 1px edge that says which boundary the split lands on. */
	const FLinearColor DropEdgeColour(0.35f, 0.72f, 1.f, 0.9f);

	constexpr float DropEdgeThickness = 2.f;
}

TSharedRef<FUnrealCanvasFaceTileDragDropOp> FUnrealCanvasFaceTileDragDropOp::New(
	const FUnrealCanvasFaceTileRef& InRef, bool bInOnFace, const FText& InLabel)
{
	TSharedRef<FUnrealCanvasFaceTileDragDropOp> Op = MakeShared<FUnrealCanvasFaceTileDragDropOp>();
	Op->Ref = InRef;
	Op->bOnFace = bInOnFace;
	Op->Label = InLabel;
	Op->Construct();
	return Op;
}

TSharedPtr<SWidget> FUnrealCanvasFaceTileDragDropOp::GetDefaultDecorator() const
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Menu.Background"))
		.Padding(FMargin(8.f, 4.f))
		[
			SNew(STextBlock).Text(Label)
		];
}

void SUnrealCanvasFaceDesignSlot::Construct(const FArguments& InArgs)
{
	Ref = InArgs._Ref;
	Label = InArgs._Label;
	bIsFace = InArgs._IsFace;
	bIsOnFace = InArgs._IsOnFace;
	bCanDrag = InArgs._CanDrag && !bIsFace;
	DropBand = InArgs._DropBand;
	OnTileDropped = InArgs._OnTileDropped;
	OnTileRemoved = InArgs._OnTileRemoved;

	ChildSlot
	[
		SNew(SOverlay)

		+ SOverlay::Slot()
		[
			InArgs._Content.Widget
		]

		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Top)
		.Padding(2.f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin(2.f))
			.ToolTipText(LOCTEXT("RemoveTile", "Take this tile off the face."))
			.Visibility(this, &SUnrealCanvasFaceDesignSlot::GetRemoveVisibility)
			.OnClicked(this, &SUnrealCanvasFaceDesignSlot::OnRemoveClicked)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.FaceDesigner.RemoveTile")))
			[
				SNew(SImage).Image(FAppStyle::GetBrush("Icons.X"))
			]
		]
	];
}

EVisibility SUnrealCanvasFaceDesignSlot::GetRemoveVisibility() const
{
	// Only a tile that is on the face can come off it, and only while the pointer is over it -- a row of
	// permanent close buttons reads as chrome, and this widget is trying to look like the node body.
	return (bIsOnFace && !bIsFace && IsHovered()) ? EVisibility::Visible : EVisibility::Collapsed;
}

FReply SUnrealCanvasFaceDesignSlot::OnRemoveClicked()
{
	OnTileRemoved.ExecuteIfBound(Ref);
	return FReply::Handled();
}

FReply SUnrealCanvasFaceDesignSlot::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bCanDrag && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		// DetectDrag rather than BeginDragDrop: a click that never travels is a click, and the palette
		// chips and face tiles both want to stay clickable for selection later.
		return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
	}
	return FReply::Unhandled();
}

FReply SUnrealCanvasFaceDesignSlot::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bCanDrag)
	{
		return FReply::Unhandled();
	}
	return FReply::Handled().BeginDragDrop(FUnrealCanvasFaceTileDragDropOp::New(Ref, bIsOnFace, Label));
}

TOptional<EUnrealCanvasFaceDropEdge> SUnrealCanvasFaceDesignSlot::ZoneAt(
	const FGeometry& Geometry, const FVector2f& ScreenSpacePosition) const
{
	const FVector2f Local = Geometry.AbsoluteToLocal(ScreenSpacePosition);
	const FVector2f Size = Geometry.GetLocalSize();
	return UnrealCanvasFaceEdits::DropZoneAt(Local.X, Local.Y, Size.X, Size.Y, DropBand);
}

FReply SUnrealCanvasFaceDesignSlot::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	const TSharedPtr<FUnrealCanvasFaceTileDragDropOp> Op = DragDropEvent.GetOperationAs<FUnrealCanvasFaceTileDragDropOp>();
	if (!Op.IsValid())
	{
		return FReply::Unhandled();
	}

	// A tile dropped on itself is refused by MoveTile (it would remove the leaf and then split nothing),
	// so do not offer it. The web has the same hole and plugs it in its designer component; this is the
	// same guard at the site that actually knows both ends of the drag.
	const bool bSelf = !bIsFace && Op->bOnFace && UnrealCanvasFaceEdits::RefsEqual(Op->Ref, Ref);

	HoverEdge = bSelf ? TOptional<EUnrealCanvasFaceDropEdge>() : ZoneAt(MyGeometry, FVector2f(DragDropEvent.GetScreenSpacePosition()));

	// Handled either way: an unset edge is "this slot's dead centre", not "some other widget should get
	// this". Letting it bubble would hand the drop to the face behind the tile and split the whole face.
	return FReply::Handled();
}

void SUnrealCanvasFaceDesignSlot::OnDragLeave(const FDragDropEvent& DragDropEvent)
{
	HoverEdge.Reset();
}

FReply SUnrealCanvasFaceDesignSlot::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	const TSharedPtr<FUnrealCanvasFaceTileDragDropOp> Op = DragDropEvent.GetOperationAs<FUnrealCanvasFaceTileDragDropOp>();
	const TOptional<EUnrealCanvasFaceDropEdge> Edge = HoverEdge;
	HoverEdge.Reset();

	if (!Op.IsValid() || !Edge.IsSet())
	{
		return FReply::Handled();
	}

	FUnrealCanvasFaceDrop Drop;
	Drop.Dropped = Op->Ref;
	Drop.bDroppedWasOnFace = Op->bOnFace;
	Drop.Target = Ref;
	Drop.bOntoFace = bIsFace;
	Drop.Edge = Edge.GetValue();

	OnTileDropped.ExecuteIfBound(Drop);
	return FReply::Handled();
}

int32 SUnrealCanvasFaceDesignSlot::OnPaint(
	const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	int32 MaxLayer = SCompoundWidget::OnPaint(
		Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	if (!HoverEdge.IsSet())
	{
		return MaxLayer;
	}

	// Painted rather than built out of widgets, so a mouse-move costs a repaint and not a layout pass --
	// and so nothing about the arrangement changes while a drag is in flight.
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	const EUnrealCanvasFaceDropEdge Edge = HoverEdge.GetValue();
	const bool bHorizontal = UnrealCanvasFaceEdits::AxisOf(Edge) == EUnrealCanvasFaceAxis::Row;
	const bool bLeading = UnrealCanvasFaceEdits::IsLeadingEdge(Edge);

	// The band is drawn at the share the new tile will actually take, not as a token stripe: the question
	// a hovering pointer is asking is "how big will it be", and the answer is a shape.
	const float Along = (bHorizontal ? Size.X : Size.Y) * UnrealCanvasFaceEdits::DefaultNewWeight;
	const FVector2f BandSize = bHorizontal ? FVector2f(Along, Size.Y) : FVector2f(Size.X, Along);
	const FVector2f BandOffset = bLeading
		? FVector2f::ZeroVector
		: (bHorizontal ? FVector2f(Size.X - Along, 0.f) : FVector2f(0.f, Size.Y - Along));

	const FSlateBrush* Fill = FAppStyle::GetBrush("WhiteBrush");

	FSlateDrawElement::MakeBox(
		OutDrawElements, ++MaxLayer,
		AllottedGeometry.ToPaintGeometry(BandSize, FSlateLayoutTransform(BandOffset)),
		Fill, ESlateDrawEffect::None, DropBandColour);

	// The bright edge marks the face boundary the split is created against, which is the one thing the
	// wash alone cannot say -- a band 35% in from the left and one 35% in from the right look identical
	// on a tile that happens to be nearly square.
	const FVector2f EdgeSize = bHorizontal ? FVector2f(DropEdgeThickness, Size.Y) : FVector2f(Size.X, DropEdgeThickness);
	const FVector2f EdgeOffset = bLeading
		? FVector2f::ZeroVector
		: (bHorizontal ? FVector2f(Size.X - DropEdgeThickness, 0.f) : FVector2f(0.f, Size.Y - DropEdgeThickness));

	FSlateDrawElement::MakeBox(
		OutDrawElements, ++MaxLayer,
		AllottedGeometry.ToPaintGeometry(EdgeSize, FSlateLayoutTransform(EdgeOffset)),
		Fill, ESlateDrawEffect::None, DropEdgeColour);

	return MaxLayer;
}

#undef LOCTEXT_NAMESPACE
