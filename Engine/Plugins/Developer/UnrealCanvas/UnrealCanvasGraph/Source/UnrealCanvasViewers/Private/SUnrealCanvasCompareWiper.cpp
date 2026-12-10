// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasCompareWiper.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Dom/JsonObject.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/ArrangedChildren.h"
#include "Rendering/DrawElements.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasCompareWiper"

namespace UnrealCanvasCompareDefs
{
	/** How wide the seam's hit area is. Wider than the line it draws, for the same reason the face
	 *  designer's grips are inflated: a divider you have to hit within two pixels is a divider you miss. */
	static constexpr float GripWidth = 16.f;

	/** The visible line. */
	static constexpr float LineWidth = 2.f;

	/** The dark edge either side of it, so the seam reads over pale content as well as dark. */
	static constexpr float CasingWidth = 1.f;

	/** The round handle at the middle of the seam, as the web wiper and the punch draw it. Grabbable over
	 *  its whole face, not just the seam's band. */
	static constexpr float HandleSize = 28.f;

	/** Neither side may be wiped away completely -- an empty half looks like the other result failed to
	 *  load rather than like a seam pushed to the edge. */
	static constexpr float MinWipe = 0.02f;
	static constexpr float MaxWipe = 0.98f;

}

SUnrealCanvasCompareWiper::SUnrealCanvasCompareWiper()
	: Children(this)
{
	SetCanTick(true);
}

void SUnrealCanvasCompareWiper::Construct(const FArguments& InArgs)
{
	Wipe = FMath::Clamp(InArgs._Wipe, UnrealCanvasCompareDefs::MinWipe, UnrealCanvasCompareDefs::MaxWipe);
	LeftNavigation = InArgs._LeftNavigation;
	RightNavigation = InArgs._RightNavigation;
	LeftPlayback = InArgs._LeftPlayback;
	RightPlayback = InArgs._RightPlayback;

	const TSharedRef<SWidget> Left = InArgs._LeftContent.IsValid()
		? InArgs._LeftContent.ToSharedRef()
		: SNullWidget::NullWidget;

	const TSharedRef<SWidget> Right = InArgs._RightContent.IsValid()
		? InArgs._RightContent.ToSharedRef()
		: SNullWidget::NullWidget;

	// Order is paint order, and paint order is the contract this panel's OnPaint reads: 0 left, 1 right,
	// 2 seam, 3 handle. Index-addressed rather than named because slotless children carry no data of their own.
	Children.Add(
		SNew(SBox)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Compare.A")))
		[
			Left
		]);

	Children.Add(
		SNew(SBox)
		// Every gesture belongs to side A -- see the class comment. Hit-test-invisible rather than
		// disabled: disabling would grey the widget out, and the whole point is that the two halves look
		// like one picture.
		.Visibility(EVisibility::HitTestInvisible)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Compare.B")))
		[
			Right
		]);

	Children.Add(
		SNew(SBorder)
		// SBorder defaults to SelfHitTestInvisible, which would make the seam un-clickable and -- worse
		// for the harness -- un-*findable*: an unarranged-looking row in the widget mirror with nothing to
		// aim a drag at.
		.Visibility(EVisibility::Visible)
		.BorderImage(FAppStyle::GetBrush("NoBorder"))
		.ToolTipText(LOCTEXT("SeamTip", "Drag to wipe between the two results."))
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Compare.Divider"))));

	// The handle's hit area: wider than the seam's band, so a press on the edge of the knob reaches this
	// panel rather than side A (which would take it as a click on the picture). Drawn by OnPaint.
	Children.Add(
		SNew(SBorder)
		.Visibility(EVisibility::Visible)
		.BorderImage(FAppStyle::GetBrush("NoBorder"))
		.ToolTipText(LOCTEXT("SeamTip", "Drag to wipe between the two results."))
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Compare.Handle"))));
}

FVector2D SUnrealCanvasCompareWiper::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	// The larger of the two, not their sum: they occupy the same space. A compare of a 4K still and a
	// 512px one wants the room the 4K one wants.
	FVector2D Desired = FVector2D::ZeroVector;
	for (int32 Index = 0; Index < 2 && Index < Children.Num(); ++Index)
	{
		const TSharedRef<const SWidget> Child = Children.GetChildAt(Index);
		if (Child->GetVisibility() != EVisibility::Collapsed)
		{
			Desired = FVector2D::Max(Desired, FVector2D(Child->GetDesiredSize()));
		}
	}
	return Desired;
}

FChildren* SUnrealCanvasCompareWiper::GetChildren()
{
	return &Children;
}

void SUnrealCanvasCompareWiper::OnArrangeChildren(
	const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	const FVector2f LocalSize = FVector2f(AllottedGeometry.GetLocalSize());
	const float SeamX = LocalSize.X * Wipe;

	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		const TSharedRef<SWidget> Child = ConstCastSharedRef<SWidget>(Children.GetChildAt(Index));
		if (!ArrangedChildren.Accepts(Child->GetVisibility()))
		{
			continue;
		}

		// The seam is a strip; both results get the WHOLE panel. That is what makes the comparison
		// meaningful -- each side is drawn exactly where it would be if it were alone, so a pixel of the
		// subject is at the same screen position in both, and the clip in OnPaint is the only difference
		// between them.
		const bool bIsSeam = (Index == 2);
		const bool bIsHandle = (Index == 3);

		FVector2f Offset = FVector2f::ZeroVector;
		FVector2f Size = LocalSize;
		if (bIsSeam)
		{
			Offset = FVector2f(SeamX - UnrealCanvasCompareDefs::GripWidth * 0.5f, 0.f);
			Size = FVector2f(UnrealCanvasCompareDefs::GripWidth, LocalSize.Y);
		}
		else if (bIsHandle)
		{
			Size = FVector2f(UnrealCanvasCompareDefs::HandleSize);
			Offset = FVector2f(SeamX, LocalSize.Y * 0.5f) - Size * 0.5f;
		}

		ArrangedChildren.AddWidget(Child->GetVisibility(),
			AllottedGeometry.MakeChild(Child, Size, FSlateLayoutTransform(Offset)));
	}
}

int32 SUnrealCanvasCompareWiper::OnPaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	FArrangedChildren Arranged(EVisibility::Visible);
	ArrangeChildren(AllottedGeometry, Arranged);

	const FVector2f LocalSize = FVector2f(AllottedGeometry.GetLocalSize());
	const float SeamX = LocalSize.X * Wipe;

	const bool bIsEnabled = ShouldBeEnabled(bParentEnabled);
	int32 MaxLayer = LayerId;

	for (int32 Index = 0; Index < Arranged.Num(); ++Index)
	{
		const FArrangedWidget& Child = Arranged[Index];

		// ── Only the RIGHT side is clipped, and that asymmetry is deliberate ─────
		// Side A is painted whole and B is painted over the right of it, rather than each being clipped
		// to its own half. Visually the two are identical; for the mouse they are not. Slate's hit grid is
		// built from the paint, so a clipped A stops answering for the half of the panel B covers -- and
		// since B is hit-test-invisible by design, a drag begun on the right of the seam would land on
		// nothing at all and the picture would only pan while the pointer was on the left. Painting A
		// whole keeps one continuous surface under the whole compare, which is what "both sides share one
		// view" has to mean to the hand as well as to the eye.
		const bool bClip = (Index == 1);

		if (bClip)
		{
			OutDrawElements.PushClip(FSlateClippingZone(
				AllottedGeometry.ToPaintGeometry(
					FVector2f(LocalSize.X - SeamX, LocalSize.Y),
					FSlateLayoutTransform(FVector2f(SeamX, 0.f)))));
		}

		const int32 ChildLayer = Child.Widget->Paint(
			Args.WithNewParent(this),
			Child.Geometry,
			MyCullingRect,
			OutDrawElements,
			MaxLayer + 1,
			InWidgetStyle,
			bIsEnabled);

		if (bClip)
		{
			OutDrawElements.PopClip();
		}

		MaxLayer = FMath::Max(MaxLayer, ChildLayer);
	}

	// The line itself, over everything. Drawn here rather than as the seam widget's own border so that
	// it is one pixel-snapped rectangle at the true seam, independent of how wide the grip's hit area is
	// -- the two are different numbers on purpose and drawing the hit area would put a 16px bar over the
	// picture.
	//
	// Two rectangles, not one, and the second is not decoration. A single light line is invisible over
	// light content, which for this widget is not a cosmetic complaint: generated stills are very often
	// a subject on a white background, and a seam you cannot see over white is a seam you cannot see on
	// the most common thing anyone will compare. Two generated dogs on white, side by side, showed
	// nothing between them at all. So a dark casing goes down first and the light line sits inside it --
	// whichever way the content goes, one of the two contrasts with it. Same reason a video player's
	// scrub handle is outlined.
	++MaxLayer;
	auto Stripe = [&](float Width, const FLinearColor& Tint)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayer,
			AllottedGeometry.ToPaintGeometry(
				FVector2f(Width, LocalSize.Y),
				FSlateLayoutTransform(FVector2f(SeamX - Width * 0.5f, 0.f))),
			FAppStyle::GetBrush("WhiteBrush"),
			ESlateDrawEffect::None,
			Tint);
	};

	const FLinearColor Casing(0.f, 0.f, 0.f, 0.45f);
	const FLinearColor DragBlue(0.15f, 0.55f, 1.f);
	Stripe(UnrealCanvasCompareDefs::LineWidth + 2.f * UnrealCanvasCompareDefs::CasingWidth, Casing);
	Stripe(UnrealCanvasCompareDefs::LineWidth, bDragging ? DragBlue : FLinearColor(1.f, 1.f, 1.f, 0.9f));

	// The handle at the middle of the seam, cased like the line, with the web's arrows in it.
	++MaxLayer;
	const FVector2f Centre(SeamX, LocalSize.Y * 0.5f);
	auto Disc = [&](const FSlateBrush& Brush, float Diameter, const FLinearColor& Tint)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayer,
			AllottedGeometry.ToPaintGeometry(FVector2f(Diameter), FSlateLayoutTransform(Centre - FVector2f(Diameter * 0.5f))),
			&Brush,
			ESlateDrawEffect::None,
			Tint);
	};
	constexpr float CasedSize = UnrealCanvasCompareDefs::HandleSize + 2.f * UnrealCanvasCompareDefs::CasingWidth;
	static const FSlateRoundedBoxBrush CasingBrush(FLinearColor::White, CasedSize * 0.5f);
	static const FSlateRoundedBoxBrush HandleBrush(FLinearColor::White, UnrealCanvasCompareDefs::HandleSize * 0.5f);
	Disc(CasingBrush, CasedSize, Casing);
	Disc(HandleBrush, UnrealCanvasCompareDefs::HandleSize, FLinearColor(1.f, 1.f, 1.f, 0.9f));

	++MaxLayer;
	const FString Arrows(TEXT("< >"));
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 8);
	const FVector2f ArrowsSize = FVector2f(
		FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Arrows, Font));
	FSlateDrawElement::MakeText(
		OutDrawElements,
		MaxLayer,
		AllottedGeometry.ToPaintGeometry(ArrowsSize, FSlateLayoutTransform(Centre - ArrowsSize * 0.5f)),
		Arrows,
		Font,
		ESlateDrawEffect::None,
		bDragging ? DragBlue : FLinearColor(0.2f, 0.2f, 0.2f, 1.f));

	return MaxLayer;
}

bool SUnrealCanvasCompareWiper::IsOnSeam(const FGeometry& Geometry, const FVector2f& ScreenPosition) const
{
	const FVector2f Local = FVector2f(Geometry.AbsoluteToLocal(ScreenPosition));
	const FVector2f Size = FVector2f(Geometry.GetLocalSize());
	const float SeamX = Size.X * Wipe;
	return FMath::Abs(Local.X - SeamX) <= UnrealCanvasCompareDefs::GripWidth * 0.5f
		|| FVector2f::Distance(Local, FVector2f(SeamX, Size.Y * 0.5f)) <= UnrealCanvasCompareDefs::HandleSize * 0.5f;
}

void SUnrealCanvasCompareWiper::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SyncFollower();
	SyncFollowerPlayback();
}

void SUnrealCanvasCompareWiper::SyncFollowerPlayback()
{
	if (!LeftPlayback.IsValid() || !RightPlayback.IsValid())
	{
		return;
	}

	// One direction only, as with the view: side B is hit-test-invisible, so it has no gestures of its
	// own and there is nothing coming back. What that costs is worth naming -- pausing the compare is A's
	// click, and there is no way to pause only the reference. That is the intended reading of a compare
	// rather than a limitation to route around: two takes at two different moments is the state this
	// exists to prevent.
	RightPlayback->AdoptTransport(LeftPlayback->GetTransport());
}

void SUnrealCanvasCompareWiper::SyncFollower()
{
	if (!LeftNavigation.IsValid() || !RightNavigation.IsValid())
	{
		return;
	}

	// Both rules -- when to push, and what an invalid state means -- are shared with the grid, because a
	// seam and a grid are the same contract at different arities. See UnrealCanvasViewSync.
	if (const TOptional<FUnrealCanvasNavigationState> Changed =
			UnrealCanvasViewSync::ConsumeChangedView(LeftNavigation, LastPushed))
	{
		UnrealCanvasViewSync::ApplyView(*RightNavigation, Changed.GetValue());
	}
}

void SUnrealCanvasCompareWiper::SetWipeFromLocalX(float LocalX, const FGeometry& Geometry)
{
	const float Width = FMath::Max(1.f, static_cast<float>(Geometry.GetLocalSize().X));
	const float Next = FMath::Clamp(LocalX / Width, UnrealCanvasCompareDefs::MinWipe, UnrealCanvasCompareDefs::MaxWipe);

	if (!FMath::IsNearlyEqual(Next, Wipe))
	{
		Wipe = Next;
		// Layout, not Paint: the seam widget's arrangement moves with it, and a Paint-only invalidation
		// would slide the line while leaving the thing you are dragging behind.
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

FReply SUnrealCanvasCompareWiper::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	// The band, not the widget. This handler sees presses that bubbled up from side A as well (an image
	// preview that decided the click was not a pan), and starting a wipe from the middle of the picture
	// would make the seam jump under a click that was aimed at something else entirely.
	if (!IsOnSeam(MyGeometry, FVector2f(MouseEvent.GetScreenSpacePosition())))
	{
		return FReply::Unhandled();
	}

	const float LocalX = static_cast<float>(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()).X);
	bDragging = true;
	SetWipeFromLocalX(LocalX, MyGeometry);
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SUnrealCanvasCompareWiper::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || !HasMouseCapture())
	{
		return FReply::Unhandled();
	}

	SetWipeFromLocalX(
		static_cast<float>(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()).X), MyGeometry);
	return FReply::Handled();
}

FReply SUnrealCanvasCompareWiper::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	bDragging = false;
	return FReply::Handled().ReleaseMouseCapture();
}

FCursorReply SUnrealCanvasCompareWiper::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	if (bDragging || IsOnSeam(MyGeometry, FVector2f(CursorEvent.GetScreenSpacePosition())))
	{
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	}
	return FCursorReply::Unhandled();
}

#undef LOCTEXT_NAMESPACE
