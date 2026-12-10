// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasImagePreview.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "Dom/JsonObject.h"
#include "UnrealCanvasImageBrushCache.h"
#include "UnrealCanvasImageDecode.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasImagePreview"

namespace UnrealCanvasImageView
{
	/** Fit is the floor. Zooming out past the whole picture only ever produces a smaller picture in a
	 *  bigger empty box, and it costs the user the one view they can always get back to. */
	static constexpr float MinZoom = 1.f;

	/** 32x fit is enough to read the pixels of a 4K still in a 1000px pane and stops a stray wheel
	 *  burst from leaving the user somewhere they cannot see how to escape. */
	static constexpr float MaxZoom = 32.f;

	/** Per wheel notch. Matches the feel of the web's zoomable image closely enough that muscle
	 *  memory transfers, which is the only bar that matters for a gesture this common. */
	static constexpr float ZoomPerNotch = 1.15f;

	/** Tag on a carried view. Distinct from the scene viewer's orbit schema, which is the entire point:
	 *  the host offers whatever it is carrying to whatever it just built, and a mesh's orbit arriving
	 *  here has to be declined rather than read as a pan. */
	static const FName ViewSchema(TEXT("UnrealCanvas.Image.View.v1"));
}

/**
 * Draws a brush aspect-preserved inside whatever space it is given, optionally zoomable and pannable.
 *
 * A leaf rather than an `SImage` in an `SScaleBox` because SScaleBox lives in UMG, and pulling UMG
 * into a module that exists to show result files would be a heavy dependency for twelve lines of
 * arithmetic.
 *
 * Zoom is expressed as a multiple of *fit*, not of the source's pixels. Fit is the state the user
 * can see and the widget can always restore; a percentage of native resolution would additionally be
 * a lie whenever a server-generated mip is standing in for the source, which is the common case.
 */
class SUnrealCanvasFittedImage : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasFittedImage)
		: _AllowZoomPan(false)
	{}
		SLATE_ARGUMENT(TSharedPtr<FSlateDynamicImageBrush>, Brush)
		SLATE_ARGUMENT(bool, AllowZoomPan)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		Brush = InArgs._Brush;
		bAllowZoomPan = InArgs._AllowZoomPan;
	}

	float GetZoom() const { return Zoom; }

	void ResetView()
	{
		Zoom = UnrealCanvasImageView::MinZoom;
		Pan = FVector2f::ZeroVector;
	}

	/**
	 * The view in portable units, for handing to the widget replacing this one.
	 *
	 * `Zoom` is already portable -- it is a multiple of fit, so 4x means the same thing over a 4K still
	 * and a 512px one. `Pan` is not: it is pane pixels, and the same pixel offset lands on a different
	 * part of a picture whose aspect changed, which a re-generation is free to do. Reported as a
	 * fraction of the drawn extent it becomes "the part of the image I am looking at", which is the
	 * thing worth carrying.
	 *
	 * Geometry from the last tick rather than a stored pane size: this widget does not track its own
	 * allotment, and the tick geometry is the same number `OnPaint` used, which is what the fraction
	 * has to agree with.
	 */
	void GetView(float& OutZoom, FVector2f& OutPanFraction) const
	{
		OutZoom = Zoom;
		OutPanFraction = FVector2f::ZeroVector;

		FVector2f Drawn, Offset;
		if (ComputeLayout(FVector2f(GetTickSpaceGeometry().GetLocalSize()), Zoom, Pan, Drawn, Offset)
			&& Drawn.X > 0.f && Drawn.Y > 0.f)
		{
			OutPanFraction = ClampPan(Pan, FVector2f(GetTickSpaceGeometry().GetLocalSize()), Drawn) / Drawn;
		}
	}

	/**
	 * Adopt a view reported by `GetView`. The zoom lands now; the pan lands on the next tick.
	 *
	 * Deferred because this is called on a leaf built *this* frame -- a restored view arrives with the
	 * fresh widget that replaced the old one -- and a widget that has never been arranged has a local
	 * size of zero, so turning the fraction back into pixels against it would silently produce a pan of
	 * nothing. Stashing it is the difference between "the pan is restored" and "the pan is restored
	 * except on the one path anybody uses".
	 */
	void SetView(float InZoom, const FVector2f& InPanFraction)
	{
		Zoom = FMath::Clamp(InZoom, UnrealCanvasImageView::MinZoom, UnrealCanvasImageView::MaxZoom);
		Pan = FVector2f::ZeroVector;
		PendingPanFraction = InPanFraction;
	}

	virtual void Tick(const FGeometry& AllottedGeometry, const double, const float) override
	{
		if (!PendingPanFraction.IsSet())
		{
			return;
		}

		const FVector2f Available(AllottedGeometry.GetLocalSize());
		FVector2f Drawn, Offset;
		if (Available.X <= 0.f || !ComputeLayout(Available, Zoom, FVector2f::ZeroVector, Drawn, Offset))
		{
			// Still nothing arranged, or nothing to draw. Kept pending rather than dropped: the next
			// tick with a real geometry is the one that can honour it.
			return;
		}

		Pan = ClampPan(PendingPanFraction.GetValue() * Drawn, Available, Drawn);
		PendingPanFraction.Reset();
	}

	virtual int32 OnPaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		FVector2f Drawn, Offset;
		if (!ComputeLayout(AllottedGeometry.GetLocalSize(), Zoom, Pan, Drawn, Offset))
		{
			return LayerId;
		}

		const bool bEnabled = ShouldBeEnabled(bParentEnabled);
		const ESlateDrawEffect Effects = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;

		FSlateDrawElement::MakeBox(
			OutDrawElements,
			LayerId,
			AllottedGeometry.ToPaintGeometry(Drawn, FSlateLayoutTransform(Offset)),
			Brush.Get(),
			Effects,
			Brush->GetTint(InWidgetStyle) * InWidgetStyle.GetColorAndOpacityTint());

		return LayerId;
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		// The image's natural size, as SImage reports: a details panel wants it, and a node tile
		// constrains it. Reporting the tile size here instead would make the widget unusable in
		// any slot that has not already decided how big the picture is.
		return Brush.IsValid() ? FVector2D(Brush->ImageSize.X, Brush->ImageSize.Y) : FVector2D::ZeroVector;
	}

	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (!bAllowZoomPan)
		{
			// Unhandled on purpose: in a node tile the wheel is the graph panel's zoom, and swallowing
			// it would make the canvas stop responding wherever a picture happens to be under the mouse.
			return FReply::Unhandled();
		}

		const float NewZoom = FMath::Clamp(
			Zoom * FMath::Pow(UnrealCanvasImageView::ZoomPerNotch, MouseEvent.GetWheelDelta()),
			UnrealCanvasImageView::MinZoom,
			UnrealCanvasImageView::MaxZoom);

		ZoomAbout(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()), NewZoom, MyGeometry.GetLocalSize());
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (!bAllowZoomPan || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return FReply::Unhandled();
		}

		// Captured even at fit, where panning does nothing: the alternative is a drag that starts
		// working halfway through because the user zoomed in mid-gesture, which is worse than a drag
		// that does nothing predictable.
		return FReply::Handled().CaptureMouse(SharedThis(this)).PreventThrottling();
	}

	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (!bAllowZoomPan || !HasMouseCapture())
		{
			return FReply::Unhandled();
		}

		Pan += MouseEvent.GetCursorDelta();
		ClampPanInPlace(MyGeometry.GetLocalSize());
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (!HasMouseCapture() || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return FReply::Unhandled();
		}

		return FReply::Handled().ReleaseMouseCapture();
	}

	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (!bAllowZoomPan || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return FReply::Unhandled();
		}

		// The escape hatch. Any zoom/pan surface needs one gesture that always returns the whole
		// picture, or a user who has zoomed into a corner has no way back short of closing the view.
		ResetView();
		return FReply::Handled();
	}

	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override
	{
		return bAllowZoomPan && Zoom > UnrealCanvasImageView::MinZoom
			? FCursorReply::Cursor(EMouseCursor::GrabHand)
			: FCursorReply::Unhandled();
	}

private:
	/** Where the picture lands, given the space, the zoom and the pan. False when there is nothing to
	 *  draw. One implementation so painting and hit-testing cannot disagree about where the image is. */
	bool ComputeLayout(
		const FVector2f& Available,
		float InZoom,
		const FVector2f& InPan,
		FVector2f& OutDrawn,
		FVector2f& OutOffset) const
	{
		if (!Brush.IsValid())
		{
			return false;
		}

		const float ImageX = float(Brush->ImageSize.X);
		const float ImageY = float(Brush->ImageSize.Y);
		if (Available.X <= 0.f || Available.Y <= 0.f || ImageX <= 0.f || ImageY <= 0.f)
		{
			return false;
		}

		const float Scale = FMath::Min(Available.X / ImageX, Available.Y / ImageY) * InZoom;
		OutDrawn = FVector2f(ImageX * Scale, ImageY * Scale);
		OutOffset = (Available - OutDrawn) * 0.5f + ClampPan(InPan, Available, OutDrawn);
		return true;
	}

	/** Keeps the picture covering the pane on any axis where it is larger than the pane, and centred
	 *  on any axis where it is not. Without this the image can be flicked off screen entirely, which
	 *  reads as the viewer having lost the result. */
	FVector2f ClampPan(const FVector2f& InPan, const FVector2f& Available, const FVector2f& Drawn) const
	{
		const FVector2f Slack = (Drawn - Available) * 0.5f;
		return FVector2f(
			Slack.X > 0.f ? FMath::Clamp(InPan.X, -Slack.X, Slack.X) : 0.f,
			Slack.Y > 0.f ? FMath::Clamp(InPan.Y, -Slack.Y, Slack.Y) : 0.f);
	}

	void ClampPanInPlace(const FVector2f& Available)
	{
		FVector2f Drawn, Offset;
		if (ComputeLayout(Available, Zoom, Pan, Drawn, Offset))
		{
			Pan = ClampPan(Pan, Available, Drawn);
		}
	}

	/** Changes the zoom while holding the image point under `LocalPoint` still -- the difference
	 *  between zooming into what you are looking at and zooming into the middle of the pane. */
	void ZoomAbout(const FVector2f& LocalPoint, float NewZoom, const FVector2f& Available)
	{
		FVector2f Drawn, Offset;
		if (!ComputeLayout(Available, Zoom, Pan, Drawn, Offset) || Drawn.X <= 0.f || Drawn.Y <= 0.f)
		{
			Zoom = NewZoom;
			return;
		}

		// Where the cursor is over the picture, in units of the picture: unchanged by the zoom, which
		// is what makes it usable as the anchor.
		const FVector2f Fraction((LocalPoint - Offset) / Drawn);

		Zoom = NewZoom;

		FVector2f NewDrawn, NewCentredOffset;
		if (ComputeLayout(Available, Zoom, FVector2f::ZeroVector, NewDrawn, NewCentredOffset))
		{
			Pan = LocalPoint - Fraction * NewDrawn - (Available - NewDrawn) * 0.5f;
			Pan = ClampPan(Pan, Available, NewDrawn);
		}
	}

	TSharedPtr<FSlateDynamicImageBrush> Brush;
	bool bAllowZoomPan = false;

	/** Multiple of fit-to-pane. 1 is the whole picture. */
	float Zoom = UnrealCanvasImageView::MinZoom;

	/** Offset from centred, in local pixels. Stored unclamped and clamped at use, so widening the pane
	 *  brings a panned-away picture back rather than leaving it stuck where a smaller pane pinned it. */
	FVector2f Pan = FVector2f::ZeroVector;

	/** A restored pan waiting for a geometry to be expressed against. See SetView. */
	TOptional<FVector2f> PendingPanFraction;
};

void SUnrealCanvasImagePreview::Construct(const FArguments& InArgs)
{
	FilePath = InArgs._FilePath;
	MaxDim = InArgs._MaxDim;
	bShowErrors = InArgs._ShowErrors;
	bAllowZoomPan = InArgs._AllowZoomPan;

	// The same tag family as the video preview, for the same reason: from outside, a still that
	// decoded, one that failed and one that is still loading are three identical empty boxes, and this
	// is the most common thing a Unreal Canvas body contains -- until now the only viewer with no tag at all,
	// so a harness could ask what a node was showing everywhere except where the answer was "a
	// picture". On the widget rather than in the child slot because the slot is rebuilt per load.
	AddMetadata(MakeShared<FTagMetaData>(TEXT("UnrealCanvas.ImagePreview")));

	// See the header: a widget built this frame has not painted yet, and zero would rank it below one
	// that painted long ago and has since been culled.
	LoadPriority->Value = static_cast<int64>(GFrameCounter);

	ChildSlot[SNullWidget::NullWidget];
	BeginLoad();
}

int32 SUnrealCanvasImagePreview::OnPaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	LoadPriority->Value = static_cast<int64>(GFrameCounter);

	return SCompoundWidget::OnPaint(
		Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
}

float SUnrealCanvasImagePreview::GetZoom() const
{
	return FittedImage.IsValid() ? FittedImage->GetZoom() : 1.f;
}

FText SUnrealCanvasImagePreview::GetNavigationStatus() const
{
	if (!bAllowZoomPan)
	{
		return FText::GetEmpty();
	}

	const float Zoom = GetZoom();
	return FMath::IsNearlyEqual(Zoom, 1.f)
		? LOCTEXT("ZoomFit", "Fit")
		: FText::AsPercent(Zoom);
}

void SUnrealCanvasImagePreview::ResetNavigation()
{
	if (FittedImage.IsValid())
	{
		FittedImage->ResetView();
	}
}

/**
 * The zoom and pan, for the widget that replaces this one on a version step.
 *
 * Declines to produce anything while the view is at fit, and that is not an optimisation: the host
 * carries one state forward across an arbitrary number of steps, and a viewer that reported "fit"
 * would overwrite a camera the user set two versions ago with the default of a version they merely
 * passed through. Saying nothing lets what was carried survive.
 */
/**
 * Whether the picture has been moved off fit.
 *
 * The single statement of "this is the default view", asked by the header to decide whether to offer
 * a way back and by `SaveNavigation` to decide whether there is anything worth carrying. Two copies
 * of that test would drift into a Reset button that resets nothing, or a carried zoom the header
 * claims does not exist.
 */
bool SUnrealCanvasImagePreview::HasNavigationState() const
{
	if (!bAllowZoomPan || !FittedImage.IsValid())
	{
		return false;
	}

	float Zoom = 1.f;
	FVector2f PanFraction = FVector2f::ZeroVector;
	FittedImage->GetView(Zoom, PanFraction);
	return !FMath::IsNearlyEqual(Zoom, UnrealCanvasImageView::MinZoom);
}

FUnrealCanvasNavigationState SUnrealCanvasImagePreview::SaveNavigation() const
{
	if (!HasNavigationState())
	{
		return {};
	}

	float Zoom = 1.f;
	FVector2f PanFraction = FVector2f::ZeroVector;
	FittedImage->GetView(Zoom, PanFraction);

	const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
	Data->SetNumberField(TEXT("zoom"), Zoom);
	Data->SetNumberField(TEXT("panX"), PanFraction.X);
	Data->SetNumberField(TEXT("panY"), PanFraction.Y);

	FUnrealCanvasNavigationState State;
	State.Schema = UnrealCanvasImageView::ViewSchema;
	State.Data = Data;
	return State;
}

bool SUnrealCanvasImagePreview::RestoreNavigation(const FUnrealCanvasNavigationState& State)
{
	if (!bAllowZoomPan || State.Schema != UnrealCanvasImageView::ViewSchema || !State.Data.IsValid())
	{
		return false;
	}

	double Zoom = 0.0, PanX = 0.0, PanY = 0.0;
	if (!State.Data->TryGetNumberField(TEXT("zoom"), Zoom)
		|| !State.Data->TryGetNumberField(TEXT("panX"), PanX)
		|| !State.Data->TryGetNumberField(TEXT("panY"), PanY))
	{
		return false;
	}

	PendingZoom = float(Zoom);
	PendingPanFraction = FVector2f(float(PanX), float(PanY));
	ApplyPendingView();

	// Taken either way. Reporting success only when a leaf existed would make the return value mean
	// "the picture had already decoded", and every caller reads it as "this viewer understood the
	// state" -- which it did, and which is what decides whether the host keeps carrying it.
	return true;
}

/** Hands a restored view to the leaf, if there is one. Called both on restore and after each rebuild,
 *  because a decode finishing is what usually produces the leaf and the restore lands before it. */
void SUnrealCanvasImagePreview::ApplyPendingView()
{
	if (PendingZoom.IsSet() && FittedImage.IsValid())
	{
		FittedImage->SetView(PendingZoom.GetValue(), PendingPanFraction);
		PendingZoom.Reset();
	}
}

void SUnrealCanvasImagePreview::SetFile(const FString& InAbsolutePath, int32 InMaxDim)
{
	if (FilePath == InAbsolutePath && MaxDim == InMaxDim)
	{
		return;
	}

	FilePath = InAbsolutePath;
	MaxDim = InMaxDim;
	BeginLoad();
}

bool SUnrealCanvasImagePreview::HasImage() const
{
	return Brush.IsValid();
}

void SUnrealCanvasImagePreview::BeginLoad()
{
	// Anything still queued or in flight belongs to the previous file, and the cancellation is what
	// keeps its completion from landing on this one.
	if (LoadTicket != 0)
	{
		FUnrealCanvasImageLoadQueue::Get().Cancel(LoadTicket);
		LoadTicket = 0;
	}

	Brush.Reset();
	LoadError.Reset();
	bLoading = false;

	if (FilePath.IsEmpty())
	{
		RebuildContent();
		return;
	}

	if (!UnrealCanvasImageDecode::CanDecodePath(FilePath))
	{
		LoadError = LOCTEXT("NoDecoder", "No decoder for this image format.").ToString();
		RebuildContent();
		return;
	}

	// Keyed on the source file, not on whichever mip the loader ends up choosing: the mip is a
	// cheaper way to draw the same picture, and a mip appearing later must not read as a new image.
	const FName ResourceName = FUnrealCanvasImageBrushCache::MakeResourceName(FilePath, MaxDim);

	if (const TSharedPtr<FSlateDynamicImageBrush> Cached = FUnrealCanvasImageBrushCache::Get().Find(ResourceName))
	{
		// Already on screen somewhere else. Taking it now rather than through the async path is what
		// keeps a node re-entering view from flickering through an empty frame.
		Brush = Cached;
		RebuildContent();
		return;
	}

	bLoading = true;
	RebuildContent();

	// The decode itself belongs to the queue: it is the one place that knows how many are already
	// running and which of the ones waiting is in front of the user. This widget only says what it
	// wants and how badly (`LoadPriority`, restamped every paint).
	FUnrealCanvasImageLoadQueue::FRequest Request;
	Request.Path = FilePath;
	Request.MaxDim = MaxDim;
	Request.ResourceName = ResourceName;
	Request.Owner = AsShared();
	Request.Priority = LoadPriority;
	Request.OnLoaded = FUnrealCanvasImageLoadQueue::FOnImageLoaded::CreateSP(this, &SUnrealCanvasImagePreview::FinishLoad);

	LoadTicket = FUnrealCanvasImageLoadQueue::Get().Submit(MoveTemp(Request));
}

void SUnrealCanvasImagePreview::FinishLoad(TSharedPtr<FSlateDynamicImageBrush> InBrush, const FString& Error)
{
	LoadTicket = 0;
	bLoading = false;
	Brush = MoveTemp(InBrush);
	LoadError = Brush.IsValid() ? FString() : Error;

	RebuildContent();
}

void SUnrealCanvasImagePreview::RebuildContent()
{
	if (Brush.IsValid())
	{
		// A fresh leaf per file, which is also how the view resets: a new picture arriving at the old
		// zoom and pan would show the user a corner of something they have not seen whole yet.
		ChildSlot
		[
			SAssignNew(FittedImage, SUnrealCanvasFittedImage)
				// Built only once a brush exists, so its presence is the assertion "a picture is on
				// screen" -- which is not the same statement as "an image preview was built".
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ImagePreview.Image")))
				.Brush(Brush)
				.AllowZoomPan(bAllowZoomPan)
		];

		// The one exception to the reset above, and the reason it is here rather than in the caller:
		// this is where the leaf a restore was waiting for comes into existence, and every other path
		// into it (a new file, a failed decode) has already cleared nothing to apply.
		ApplyPendingView();
		return;
	}

	FittedImage.Reset();

	if (!LoadError.IsEmpty() && bShowErrors)
	{
		ChildSlot
		[
			SNew(STextBlock)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ImagePreview.Status")))
				.Text(FText::FromString(LoadError))
				.AutoWrapText(true)
				.Justification(ETextJustify::Center)
		];
		return;
	}

	// Loading, or a failure this slot is too small to explain. Deliberately nothing rather than a
	// spinner: a canvas opening shows dozens of these at once, and dozens of animating widgets is a
	// repaint cost paid for the whole time the editor is open, not just while loading.
	ChildSlot[SNullWidget::NullWidget];
}

#undef LOCTEXT_NAMESPACE
