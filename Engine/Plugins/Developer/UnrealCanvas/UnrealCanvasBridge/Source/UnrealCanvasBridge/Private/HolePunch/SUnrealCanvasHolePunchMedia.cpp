// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/SUnrealCanvasHolePunchMedia.h"

#include "Engine/Engine.h"
#include "FileMediaSource.h"
#include "HAL/IConsoleManager.h"
#include "HolePunch/UnrealCanvasPunchMediaKinds.h"
#include "HolePunch/UnrealCanvasPunchSound.h"
#include "HolePunch/UnrealCanvasPunchTmvCache.h"
#include "HolePunch/UnrealCanvasPunchVideoRotation.h"
#include "Async/Async.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "DynamicRHI.h"
#include "IMediaModule.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "UnrealCanvasHolePunchBinding.h"
#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
#include "SharedMemoryMediaSource.h"
#endif
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MediaPlayerFacade.h"
#include "MediaPlayerOptions.h"
#include "Modules/ModuleManager.h"
#include "TextureResource.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleDefaults.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasPunchMedia, Log, All);

namespace UE::UnrealCanvasPunchMedia::Private
{
	/**
	 * Paints a color over a box's corners outside a rounded rect. It draws an outline whose inner edge is that rect:
	 * along the edges the outline lies outside the box, so the clip to the box leaves only the corners.
	 */
	class SCornerMask : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCornerMask) {}
			/** The corner radius, and the box's width it is measured against, both in CSS pixels. */
			SLATE_ATTRIBUTE(float, CssRadius)
			SLATE_ATTRIBUTE(double, CssWidth)
			SLATE_ATTRIBUTE(FLinearColor, Color)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			CssRadius = InArgs._CssRadius;
			CssWidth = InArgs._CssWidth;
			Color = InArgs._Color;
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D::ZeroVector;
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FVector2f Size = AllottedGeometry.GetLocalSize();
			const double Width = CssWidth.Get();
			const float Radius = Width > 0.0 ? CssRadius.Get() * static_cast<float>(Size.X / Width) : 0.0f;
			if (Radius <= 0.0f || Size.X <= 0.0f || Size.Y <= 0.0f)
			{
				return LayerId;
			}

			// The tint is the fill, which stays clear; the outline carries the color.
			const FSlateRoundedBoxBrush Mask(FLinearColor::Transparent, Radius * 2.0f, Color.Get(), Radius);
			OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry));
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1,
				AllottedGeometry.ToPaintGeometry(Size + FVector2f(Radius * 2.0f), FSlateLayoutTransform(FVector2f(-Radius))),
				&Mask, ESlateDrawEffect::None, FLinearColor::Transparent);
			OutDrawElements.PopClip();
			return LayerId + 1;
		}

	private:
		TAttribute<float> CssRadius;
		TAttribute<double> CssWidth;
		TAttribute<FLinearColor> Color;
	};

	/**
	 * Draws a brush scaled to fit its box and centered, as an SImage in an SScaleBox with ScaleToFit, but fitted to the
	 * box it is painted in. SScaleBox fits its child to the box it was last painted in, so a surface that was hidden
	 * while the canvas zoomed came back with its picture at the old size for a frame or two.
	 */
	class SFitImage : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFitImage) {}
			SLATE_ARGUMENT(const FSlateBrush*, Image)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Image = InArgs._Image;
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return Image ? FVector2D(Image->ImageSize) : FVector2D::ZeroVector;
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const FVector2f Size = AllottedGeometry.GetLocalSize();
			if (!Image || Image->DrawAs == ESlateBrushDrawType::NoDrawType || Size.X <= 0.0f || Size.Y <= 0.0f)
			{
				return LayerId;
			}

			FVector2f Fitted = Size;
			const FVector2f ImageSize = Image->ImageSize;
			if (ImageSize.X > 0.0f && ImageSize.Y > 0.0f)
			{
				Fitted = ImageSize * FMath::Min(Size.X / ImageSize.X, Size.Y / ImageSize.Y);
			}
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(Fitted, FSlateLayoutTransform((Size - Fitted) * 0.5f)),
				Image, ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect,
				InWidgetStyle.GetColorAndOpacityTint() * Image->GetTint(InWidgetStyle));
			return LayerId;
		}

	private:
		const FSlateBrush* Image = nullptr;
	};
}

namespace UnrealCanvasPunchMediaDefs
{
	/** How long a player that accepted the file has to produce a frame before the
	 *  next candidate is tried. */
	constexpr double OpenTimeoutSeconds = 12.0;

	/** Kept off the clip's end, so a seek to the end lands on a frame that exists
	 *  rather than on the boundary past it, and a looping clip that should stop
	 *  at its end is stopped before its player wraps. Never more than half a
	 *  frame for a seek (EndMarginSeconds), or it lands in the frame before the
	 *  last at 30 fps. */
	constexpr int64 EndMarginTicks = ETimespan::TicksPerMillisecond * 40;

	/** The web's timestamp slack (frameTime.ts TIMESTAMP_TOLERANCE_S), at most a
	 *  quarter frame: a time within a millisecond of a frame's start counts as
	 *  that frame, on both sides, as stored timestamps can sit just under it. */
	constexpr double FrameSlackSeconds = 0.001;
	constexpr double MaxFrameSlackFrames = 0.25;

	/** That slack in frames, at a frame rate. */
	static double FrameSlackFrames(float Fps)
	{
		return FMath::Min(MaxFrameSlackFrames, FrameSlackSeconds * Fps) + 1e-6;
	}

	/** A seek for a frame goes this far past its start (FrameSeekSeconds). */
	constexpr double FramePastStartSeconds = 0.001;

	/** TrimDrift (rates: FUnrealCanvasPunchSyncGroup::NextTrimRate): how long the drift
	 *  is smoothed over and must have been read before it acts. */
	constexpr double TrimSmoothingSeconds = 0.4;
	constexpr double TrimSettleSeconds = 0.5;


	/** A scrub or step that takes longer than this to show its frame feels
	 *  laggy: a few frames at 24 fps. Median of two samples at or above it, or
	 *  one sample at twice it, asks for a TMV. */
	constexpr double SlowSeekSeconds = 0.15;

	/** Three samples below the threshold settle it: the file seeks fine. */
	constexpr int32 FastSeekSamples = 3;

	/** A seek that has not landed by now counts as a slow sample as it stands. */
	constexpr double SeekProbeTimeoutSeconds = 3.0;

	/** A carry is for a switch the web makes right after announcing it. Older
	 *  than this (from the carry to the rect that switches) it is for a switch
	 *  that never came. A second over the binding's window, so whatever the
	 *  binding carries readiness for, this tier holds the picture for. */
	constexpr double CarryAnnounceSeconds = UUnrealCanvasHolePunchBinding::CarryAnnounceSeconds + 1.0;

	/** How long a carried seek has to land before the new file is shown where it
	 *  is. Timed from the seek: the open before it can take many seconds (each
	 *  candidate player gets OpenTimeoutSeconds), and the old picture stays up
	 *  through it rather than blanking. */
	constexpr double CarryTimeoutSeconds = 3.0;

	/** Slot 1: a drift found this soon after a resync is where that resync
	 *  landed, and teaches the next one how far ahead to aim. */
	constexpr double ResyncLearnSeconds = 3.0;

	/** Slot 1: the most a resync aims ahead, for a seek that takes this long. */
	constexpr double MaxResyncLeadSeconds = 1.0;

	/** A grouped clip parked by a seek whose landed frame still reads off the
	 *  time asked for (a first frame after 0, a decoder a frame out) counts as
	 *  parked this long after the seek, so it does not hold its group for good. */
	constexpr double GroupSettleSeconds = 1.0;

	/** A Merge preview's still is kept within this long edge: its texture has no
	 *  mips, so one far larger than the preview would alias. */
	constexpr int32 MaxStillSize = 1024;

	/** AppliedRangeStart after an open: the first window check moves the clip
	 *  into the window only if it is outside, so a carried open stays put. */
	constexpr double OpenedRangeStart = -2.0;

	/** An extra surface whose rect is this old belongs to a page that stopped
	 *  sending (reloading, or gone): its clip closes, sound and all. The probe
	 *  sends at least every 250 ms. */
	constexpr double StaleSurfaceSeconds = 2.0;
}

/** The live tiers by slot: UnrealCanvas.HolePunch.Status, slot 1 following slot 0,
 *  and a rebuilt panel's tiers taking over from the old ones. The panel is a
 *  nomad tab, so there is one of each. */
static TMap<int32, TWeakPtr<SUnrealCanvasHolePunchMedia>> GLiveMediaTiers;

/** Ids for the binding's slot content state. */
static uint64 GNextMediaClientId = 0;

/**
 * One player and texture for a live picture, shared by every surface showing it. A SharedMemoryMedia sender serves
 * at most four receivers per name, counted across all processes (FSharedMemoryMediaFrameMetadata::MaxNumReceivers),
 * so a surface past that would never get a frame, and each receiver copies every frame twice on the GPU.
 */
struct FUnrealCanvasPunchLiveFeed
{
	TStrongObjectPtr<UMediaPlayer> Player;
	TStrongObjectPtr<UMediaTexture> Texture;

	~FUnrealCanvasPunchLiveFeed()
	{
		if (Player.IsValid())
		{
			Player->Close();
		}
	}
};

#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
/** The open live feeds by SharedMemoryMedia name. Game thread only, as the tiers are. */
static TMap<FString, TWeakPtr<FUnrealCanvasPunchLiveFeed>> GLiveFeeds;
#endif

TSharedPtr<SUnrealCanvasHolePunchMedia> SUnrealCanvasHolePunchMedia::GetLive(int32 InSlot)
{
	const TWeakPtr<SUnrealCanvasHolePunchMedia>* Tier = GLiveMediaTiers.Find(InSlot);
	return Tier ? Tier->Pin() : nullptr;
}

FString SUnrealCanvasHolePunchMedia::DescribeLiveState(int32 InSlot)
{
	const TSharedPtr<SUnrealCanvasHolePunchMedia> Self = GetLive(InSlot);
	if (!Self.IsValid())
	{
		return TEXT("no media tier");
	}
	if (!Self->Player.IsValid())
	{
		return FString::Printf(TEXT("closed (failed=%d)"), Self->bFailed ? 1 : 0);
	}

	const UMediaPlayer* P = Self->Player.Get();
	return FString::Printf(
		TEXT("file='%s' open='%s' via %s tmv=%d swapping=%d seeks=%d median=%.0fms picture=%d wantsPlaying=%d playing=%d time=%.3fs/%.2fs rate=%.2f parked=%.3f rot=%d mips=%s%s"),
		*FPaths::GetCleanFilename(Self->OpenFile), *FPaths::GetCleanFilename(Self->PlayFile),
		*P->GetPlayerName().ToString(), Self->bPlayingTmv ? 1 : 0, Self->bSwapping ? 1 : 0,
		Self->SeekSamples.Num(), Self->MedianSeekSeconds() * 1000.0,
		Self->bHasPicture ? 1 : 0, Self->bWantsPlaying ? 1 : 0, P->IsPlaying() ? 1 : 0,
		P->GetTime().GetTotalSeconds(), P->GetDuration().GetTotalSeconds(),
		P->GetRate(), Self->ParkedSeconds, Self->ShownRotationCCW(), *Self->DescribeMipSelect(),
		Self->IsGrouped() ? *FString::Printf(TEXT(" group='%s' offset=%.3f loop=%d lead=%.1fms%s"), *Self->Group, Self->GroupOffset, P->IsLooping() ? 1 : 0, Self->LeadIn.GetSeconds() * 1000.0,
			Self->bHasGroupWindow ? *FString::Printf(TEXT(" window=%.3f..%.3f in=%d opacity=%.2f volume=%.2f"), Self->GroupWindowStart, Self->GroupWindowEnd, Self->bInWindow ? 1 : 0, Self->PictureOpacity, Self->SoundVolume()) : TEXT("")) : TEXT(""));
}

void SUnrealCanvasHolePunchMedia::Construct(const FArguments& InArgs)
{
	Binding = InArgs._Binding;
	Slot = FMath::Max(0, InArgs._Slot);
	// Apart from the viewport clients' ids (UnrealCanvasHolePunchViewport), which
	// write the same slot's state when the surface shows a mesh.
	ClientId = UUnrealCanvasHolePunchBinding::MediaClientBit | ++GNextMediaClientId;
	// Before HandOverTo below, which registers the held picture with it.
	MipProvider = MakeShared<FUnrealCanvasPunchTileVisibilityProvider, ESPMode::ThreadSafe>();

	Brush.DrawAs = ESlateBrushDrawType::Image;

	ChildSlot
	[
		SNew(SOverlay)

		// The punch's own background, so the letterbox around a clip whose aspect
		// differs from the node's matches the grey the web paints under the marker.
		// A timeline's clip has none: the clips under it show around its picture.
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FSlateColor(UUnrealCanvasHolePunchBinding::PunchBackgroundColor()))
			.Visibility_Lambda([this]() { return IsGrouped() && bHasGroupWindow ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
		]

		// The page's zoom and pan apply to the fitted picture, as the page
		// transforms its own video element, and the surface clips what leaves it.
		// A timeline clip's opacity fades the picture alone.
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.BorderImage(FStyleDefaults::GetNoBrush())
			.Padding(0.0f)
			.Visibility(EVisibility::SelfHitTestInvisible)
			.Clipping(EWidgetClipping::ClipToBounds)
			.ColorAndOpacity_Lambda([this]() { return FLinearColor(1.0f, 1.0f, 1.0f, PictureOpacity); })
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(UE::UnrealCanvasPunchMedia::Private::SFitImage)
					.Image(&Brush)
					.Visibility_Lambda([this]()
					{
						return Plan.IsSet() || ShownRotationCCW() != 0 ? EVisibility::Collapsed : GetImageVisibility();
					})
					.RenderTransform(this, &SUnrealCanvasHolePunchMedia::GetZoomTransform)
					.RenderTransformPivot(FVector2D::ZeroVector)
				]
				// A turned clip, fitted upright with the same zoom and clip.
				+ SOverlay::Slot()
				[
					SNew(SUnrealCanvasPunchPlanPicture)
					.Brush(&Brush)
					.Rotation(this, &SUnrealCanvasHolePunchMedia::ShownRotationCCW)
					.Visibility_Lambda([this]()
					{
						return !Plan.IsSet() && ShownRotationCCW() != 0 ? GetImageVisibility() : EVisibility::Collapsed;
					})
					.RenderTransform(this, &SUnrealCanvasHolePunchMedia::GetZoomTransform)
					.RenderTransformPivot(FVector2D::ZeroVector)
				]
			]
		]

		// A Transform or Merge preview: the output canvas with the picture placed
		// in it and the editing chrome, as the page would draw it under the punch.
		// Faded by the same opacity as the fitted picture.
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.BorderImage(FStyleDefaults::GetNoBrush())
			.Padding(0.0f)
			.Visibility(EVisibility::SelfHitTestInvisible)
			.ColorAndOpacity_Lambda([this]() { return FLinearColor(1.0f, 1.0f, 1.0f, PictureOpacity); })
			[
				SAssignNew(PlanPicture, SUnrealCanvasPunchPlanPicture)
				.Brush(this, &SUnrealCanvasHolePunchMedia::GetPlanPictureBrush)
				.UnderBrush(&Brush)
				.Rotation(this, &SUnrealCanvasHolePunchMedia::GetPlanPictureRotation)
				.UnderRotation(this, &SUnrealCanvasHolePunchMedia::ShownRotationCCW)
				.Plan_Lambda([this]() { return Plan.GetPtrOrNull(); })
				.Visibility_Lambda([this]() { return Plan.IsSet() ? GetImageVisibility() : EVisibility::Collapsed; })
			]
		]

		// A surface the punch covers to its edges keeps the page's rounded corners.
		+ SOverlay::Slot()
		[
			SNew(UE::UnrealCanvasPunchMedia::Private::SCornerMask)
			.CssRadius_Lambda([this]() { return CornerRadius; })
			.CssWidth_Lambda([this]() { return ZoomRectWidth; })
			.Color_Lambda([this]() { return CornerColor; })
			.Visibility(EVisibility::HitTestInvisible)
		]
	];

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(this, &SUnrealCanvasHolePunchMedia::Reconcile));

	if (const TSharedPtr<SUnrealCanvasHolePunchMedia> Previous = GetLive(Slot))
	{
		Previous->HandOverTo(*this);
	}
	GLiveMediaTiers.Add(Slot, StaticCastWeakPtr<SUnrealCanvasHolePunchMedia>(AsWeak()));

	// The 3D tier installs the same handler unconditionally at construction; the
	// binding routes between them by view kind, so both can be bound at once.
	// The freeze-frame is slot 0's picture.
	if (UUnrealCanvasHolePunchBinding* B = Binding.Get())
	{
		TWeakPtr<SUnrealCanvasHolePunchMedia> WeakSelf = StaticCastWeakPtr<SUnrealCanvasHolePunchMedia>(AsWeak());
		if (Slot == 0)
		{
			B->SetMediaFrameHandler(FUnrealCanvasHolePunchFrameHandler::CreateLambda([WeakSelf](TFunction<void(const FString&)> Done)
			{
				const TSharedPtr<SUnrealCanvasHolePunchMedia> Self = WeakSelf.Pin();
				if (Self.IsValid())
				{
					Self->CaptureFrame(MoveTemp(Done));
				}
				else
				{
					Done(FString());
				}
			}));
		}
		B->SetMediaControlHandler(Slot, FUnrealCanvasHolePunchMediaControlHandler::CreateLambda(
			[WeakSelf](const FString& CommandJson) -> FString
			{
				const TSharedPtr<SUnrealCanvasHolePunchMedia> Self = WeakSelf.Pin();
				return Self.IsValid() ? Self->HandleControl(CommandJson) : FString();
			}));
	}
}

SUnrealCanvasHolePunchMedia::SUnrealCanvasHolePunchMedia() = default;

SUnrealCanvasHolePunchMedia::~SUnrealCanvasHolePunchMedia()
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	}

	DetachSound();

	ClosePlayer();
	CloseHeldPlayer();
	MipRegistration.Reset();
	HeldMipRegistration.Reset();
	if (UUnrealCanvasHolePunchBinding* B = Binding.Get(); B && Slot >= 2)
	{
		B->ClearSlotContentState(Slot, ClientId);
	}
	if (UUnrealCanvasHolePunchBinding* B = Binding.Get())
	{
		B->ForgetGroupMember(Slot, ClientId);
	}
}

bool SUnrealCanvasHolePunchMedia::Reconcile(float /*DeltaSeconds*/)
{
	// Whatever this tick opens, swaps or closes, ImgMedia's mip selection follows.
	ON_SCOPE_EXIT
	{
		ReconcileMipSelect();
	};

	// An older tier of a rebuilt panel: its successor has taken over.
	if (GetLive(Slot).Get() != this)
	{
		Close();
		ReleaseStill();
		return true;
	}

	UUnrealCanvasHolePunchBinding* B = Binding.Get();
	FUnrealCanvasHolePunchRect R;
	if (!B || !GetSlotRect(*B, R))
	{
		// An extra surface dropped for a moment keeps its clip where it is, as
		// SUnrealCanvasHolePunchSurfaces keeps its widget.
		const double Now = FPlatformTime::Seconds();
		if (B && Slot >= 2 && Player.IsValid())
		{
			if (GoneSince == 0.0)
			{
				GoneSince = Now;
			}
			if (Now - GoneSince < UUnrealCanvasHolePunchBinding::SurfaceGraceSeconds)
			{
				return true;
			}
		}
		Close();
		return true;
	}
	GoneSince = 0.0;
	bSurfaceAutoplay = R.bAutoplay;

	// A wipe's B side follows slot 0, never a group. A clip that leaves its group
	// plays on its own again, looping, at 1x; one that joins waits for the group.
	// A group the rect drops for a frame or two (a React remount) is kept, as an
	// extra surface is: the clip leaves once it has been unnamed for
	// SurfaceGraceSeconds. A move to another group is at once.
	const FString RectGroup = Slot != 1 && FUnrealCanvasPunchMediaKinds::Contains(R.View) ? R.Group : FString();
	if (RectGroup.Equals(Group, ESearchCase::CaseSensitive))
	{
		GroupUnnamedSince = 0.0;
		GroupOffset = R.Offset;
	}
	else
	{
		const double Now = FPlatformTime::Seconds();
		if (IsGrouped() && RectGroup.IsEmpty() && GroupUnnamedSince == 0.0)
		{
			GroupUnnamedSince = Now;
		}
		if (!IsGrouped() || !RectGroup.IsEmpty() || Now - GroupUnnamedSince >= UUnrealCanvasHolePunchBinding::SurfaceGraceSeconds)
		{
			ChangeGroup(*B, RectGroup);
			GroupOffset = R.Offset;
		}
	}
	bHasGroupWindow = R.bHasWindow;
	GroupWindowStart = R.WindowStart;
	GroupWindowEnd = R.WindowEnd;
	OpacityKeys = R.Opacity;
	VolumeKeys = R.Volume;
	// FollowGroup places a grouped clip's window, opacity and volume at the group's time. A
	// window and a volume are a group's; outside one, opacity keys run on the clip's own time.
	if (!IsGrouped())
	{
		bInWindow = true;
		PictureOpacity = static_cast<float>(FMath::Clamp(OpacityKeys.Evaluate(CurrentSeconds()), 0.0, 1.0));
	}

	ZoomScale = R.ZoomScale;
	ZoomOffset = R.ZoomOffset;
	ZoomRectWidth = R.Size.X;
	CornerRadius = R.bHasCornerColor ? R.CornerRadius : 0.0f;
	CornerColor = R.CornerColor;
	if (!R.Plan.Equals(PlanJson, ESearchCase::CaseSensitive))
	{
		PlanJson = R.Plan;
		Plan = FUnrealCanvasPunchPlan::Parse(PlanJson);
		if ((!Plan.IsSet() || !Plan->bUnderlay) && PlanPicture.IsValid())
		{
			PlanPicture->ReleaseBlend();
		}
	}
	RangeStart = R.RangeStart;
	RangeEnd = R.RangeEnd;
	ReconcileStill(R);

	// Another tier owns the punch, or the web lost its target entirely (the probe
	// sends an empty view for that). Either way the decoder goes back.
	if (!FUnrealCanvasPunchMediaKinds::Contains(R.View))
	{
		Close();
		return true;
	}

	// Slot 1 plays the wipe's second clip, or a Merge preview's foreground clip,
	// and has nothing to do without one. A still foreground is slot 0's to draw.
	const FString& SlotFile = Slot == 1 ? R.File2 : R.File;
	if (Slot == 1 && (SlotFile.IsEmpty() || UUnrealCanvasHolePunchBinding::HasStillForeground(R)))
	{
		Close();
		return true;
	}

	const FString Signature = Slot == 1
		? FString::Printf(TEXT("%s|%s|%s"), *R.View, *R.File2, *R.Hash2)
		: UUnrealCanvasHolePunchBinding::MakeSignature(R);
	if (Signature != OpenSignature)
	{
		const double Now = FPlatformTime::Seconds();
		const bool bCarry = PendingCarry.IsSet()
			&& R.ReceivedAt - PendingCarry->At < UnrealCanvasPunchMediaDefs::CarryAnnounceSeconds
			&& PendingCarry->Files.ContainsByPredicate([&SlotFile](const FString& F) { return FPaths::IsSamePath(F, SlotFile); });
		const double Seconds = bCarry ? PendingCarry->Seconds : 0.0;
		const bool bPlay = bCarry && PendingCarry->bPlaying;
		// A carry announces the next switch, matched or not, so an unused one
		// never applies to a later switch it was not meant for.
		PendingCarry.Reset();

		// What to keep up while the new file opens: the picture on screen, which
		// mid-way through an earlier carry is still the held one.
		bool bHold = false;
		if (bCarry && bReported && Player.IsValid() && Texture.IsValid() && Brush.GetResourceObject() == Texture.Get())
		{
			ReleaseHeld();
			DetachSound();
			if (!LiveFeed.IsValid())
			{
				Player->Pause();
			}
			HeldPlayer.Reset(Player.Get());
			HeldTexture.Reset(Texture.Get());
			HeldLiveFeed = MoveTemp(LiveFeed);
			HeldRotationCCW = RotationCCW;
			// The held picture keeps its mip selection, registered again before it is dropped, so its player is
			// never left without one.
			if (MipRegistration.IsActive())
			{
				HeldMipRegistration.Register(Texture.Get(), MipProvider.ToSharedRef());
				MipRegistration.Reset();
			}
			Player.Reset();
			Texture.Reset();
			bHold = true;
		}
		else if (bCarry && HeldTexture.IsValid() && Brush.GetResourceObject() == HeldTexture.Get())
		{
			bHold = true;
		}

		const bool bKeepTmvRequest = bCarry && bTmvRequested;
		Close(bHold);
		OpenFor(SlotFile, Signature, R.View == FUnrealCanvasPunchMediaKinds::LiveViewKind);
		bTmvRequested = bKeepTmvRequest && !bFailed;
		if (bCarry && !bFailed)
		{
			if (Slot == 0)
			{
				if (bHold)
				{
					// The held picture is content: the maximized curtain stays down.
					B->KeepContentReady(Signature);
				}
				else
				{
					// Nothing to hold (the old file had not shown a frame). The binding kept
					// readiness on the announcement alone, which would leave only the grey
					// background up until the carry lands: the curtain covers instead.
					B->ClearContentReady();
				}
			}
			else
			{
				// The same for an extra surface's own curtain. The held picture is not the new content, so content a
				// tier already gave up on stays left to the page instead of reading ready, which would end its failure.
				ReportSlotState(bHold && !B->IsSurfaceInSlotFailed(Slot));
			}
			CarrySeconds = Seconds;
			bCarryPlaying = bPlay;
			bCarrySeekIssued = false;
			CarryTicksSinceLanded = -1;
			CarryStartedAt = Now;
		}
		else if (!bCarry && Slot == 0)
		{
			// Nothing is held, so nothing shows until the first frame: coming back
			// to a clip that was ready before must not read ready while it reopens.
			B->ClearContentReady();
		}
	}

	if (!Player.IsValid() || !Texture.IsValid())
	{
		if (IsGrouped())
		{
			WaitForGroup(*B);
		}
		return true;
	}

	if (Sound.IsValid())
	{
		const bool bAudible = IsAudible();
		// Heard only while the user wants it playing and the file is where it should be: the player runs its
		// first frame to get a picture, and a carried switch or a swap opens from the start before it seeks.
		const bool bOwnSoundHeard = bAudible && bWantsPlaying && bReported && !bSwapping && CarrySeconds < 0.0;
		Sound->Tick(bOwnSoundHeard, SoundVolume());

		// The source's sound, while the picture is its TMV. Opened straight away, muted or not: it is how
		// the web learns the clip has sound (hasSound, for its mute toggle), and it makes unmuting instant.
		// One per tier that has its own sound: not a wipe's second clip, nor an autoplaying surface.
		if (!bPlayingTmv || bSwapping)
		{
			if (!bSwapping)
			{
				Companion.Reset();
			}
		}
		else if (HasOwnSound() && bReported && SourceHasSound.Get(true) && !bRetrySoundOnPlay && !Companion.IsValid())
		{
			// The player that opened the source plays its sound too. A tier that opened straight on a cached
			// TMV has not met one, and tries them in the source's order.
			Companion = MakeUnique<FUnrealCanvasPunchSoundCompanion>();
			Companion->Open(OpenFile, SourcePlayerName.IsNone() ? CandidatePlayersFor(OpenFile) : TArray<FName>{SourcePlayerName});
		}
		if (Companion.IsValid() && bSwapping)
		{
			// Mid-swap only the restore drives the picture, but a pause or a seek stops the sound now.
			Companion->TickSound(bAudible, SoundVolume());
			if (!PlayingIntent())
			{
				Companion->Pause();
			}
		}
		else if (Companion.IsValid())
		{
			// A grouped clip's group places its picture, so its sound follows the picture instead of leading.
			if (IsGrouped())
			{
				Companion->Follow(*Player, bWantsPlaying, bAudible, SoundVolume());
			}
			else
			{
				Companion->Tick(*Player, bWantsPlaying, bAudible, KnownFps,
					FTimespan::FromSeconds(CurrentSeconds()).GetTicks());
			}
			if (!Companion->MayHaveSound())
			{
				// No sound track is no sound. A player that failed may do better, so the next play opens
				// another, and the clip keeps its toggle.
				if (Companion->FoundNoSoundTrack())
				{
					SourceHasSound = false;
				}
				else
				{
					bRetrySoundOnPlay = true;
				}
				Companion.Reset();
			}
			else if (Companion->HasSoundTrack())
			{
				SourceHasSound = true;
			}
		}

		// Test aid (UnrealCanvas.HolePunch.SoundEnvelope 1): each sound onset against the picture's time, which is
		// how the sync is measured on a clip with a beep every second.
		// Only what is heard, and only once it has been heard quiet: the envelope is measured before the volume
		// and holds its last value when a sound stops, so a sound coming back would read as an onset.
		const bool bCompanionHeard = Companion.IsValid() && bAudible && bWantsPlaying;
		const float Envelope = FMath::Max(bOwnSoundHeard ? Sound->GetEnvelope() : 0.f,
			bCompanionHeard ? Companion->GetEnvelope() : 0.f);
		if (!bOwnSoundHeard && !bCompanionHeard)
		{
			bSoundOnset = true;
		}
		else if (!bSoundOnset && Envelope > 0.05f)
		{
			bSoundOnset = true;
			UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media sound onset with the picture at %.3fs (%ls)%ls",
				Player->GetTime().GetTotalSeconds(), *FPaths::GetCleanFilename(PlayFile),
				Companion.IsValid() ? *FString::Printf(TEXT(", sound at %.3fs"), Companion->GetSoundTime().GetTotalSeconds()) : TEXT(""));
		}
		else if (bSoundOnset && Envelope < 0.01f)
		{
			bSoundOnset = false;
		}
	}

	// A player that accepted the file can still fail later: loudly (HasError), by
	// opening with no video track it can decode (WebMMedia skips an AV1 track and
	// opens the audio), or by never producing a frame. Each hands the file on.
	// A swap is checked the same way, since the TMV can fail to open too.
	// A live picture reports no tracks: its frames are the only sign of it.
	const bool bNoPicture = !bLive && Player->IsReady() && Player->GetNumTracks(EMediaPlayerTrack::Video) == 0;
	if (bPlayingTmv && !bSwapping && Player->HasError())
	{
		// A TMV can open fine and fail later. The source still plays. One that
		// had shown a frame reopens the source as a swap, so the position comes
		// back and the reopen is checked like any open. One that never did is a
		// plain first open of the source (bReported is still false, so the open
		// checks apply and the player parks only after its first frame).
		if (bReported)
		{
			RestoreSeconds = CurrentSeconds();
			bRestorePlaying = PlayingIntent();
		}
		FallBackToSource();
		return true;
	}
	const bool bOpenFailed = (!bReported || bSwapping) && (Player->HasError() || bNoPicture || FPlatformTime::Seconds() > OpenDeadline);
	if (bOpenFailed && bLive && !Player->HasError())
	{
		// A live sender that is late or gone keeps its open: SharedMemoryMedia keeps looking for it, and the
		// picture comes back with its first frame. The page draws it meanwhile.
		if (!bFailed)
		{
			ReportFailed(TEXT("no frame from the sender"));
		}
	}
	else if (bOpenFailed)
	{
		if (!OpenWithNextPlayer())
		{
			if (bPlayingTmv)
			{
				FallBackToSource();
			}
			else
			{
				Fail(TEXT("no player produced a frame"));
			}
		}
		return true;
	}

	// Kept across a swap: the reopening player reports zero for both until open.
	if (!bLive && Player->GetDuration() > FTimespan::Zero())
	{
		KnownDuration = Player->GetDuration().GetTotalSeconds();
	}
	if (const float Fps = Player->GetVideoTrackFrameRate(INDEX_NONE, INDEX_NONE); Fps > 0.0f)
	{
		KnownFps = Fps;
	}

	// Asked every tick until it answers: before the media is open GetNumTracks
	// says zero about everything.
	if (bLive || Player->GetNumTracks(EMediaPlayerTrack::Video) > 0)
	{
		bHasPicture = true;
	}

	// Whether the source has sound, from its own player once it has shown something.
	if (!bPlayingTmv && !bSwapping && !SourceHasSound.IsSet() && bReported)
	{
		SourceHasSound = Player->GetNumTracks(EMediaPlayerTrack::Audio) > 0;
	}

	const FVector2f SurfaceSize(static_cast<float>(Texture->GetSurfaceWidth()), static_cast<float>(Texture->GetSurfaceHeight()));
	// Until its first sample a UMediaTexture is a 2x2 placeholder in its clear
	// colour, which drew as a black square before the first frame.
	const bool bHasPixels = SurfaceSize.X > 2.0 && SurfaceSize.Y > 2.0;

	if (bHasPixels && bHasPicture)
	{
		// Re-pointed every tick: a media texture can be recreated underneath us on
		// a resolution change or device reset, and a brush aimed at the old
		// resource draws nothing with no error anywhere. Mid-carry the brush
		// stays on the held picture until TickCarry moves it.
		if (CarrySeconds < 0.0 && Brush.GetResourceObject() != Texture.Get())
		{
			Brush.SetResourceObject(Texture.Get());
		}
		if (CarrySeconds < 0.0 && Brush.ImageSize != SurfaceSize)
		{
			// Feeds the picture's fit (SFitImage). Without a real image size every clip draws square.
			Brush.ImageSize = SurfaceSize;
		}

		if (!bReported)
		{
			bReported = true;
			bFailed = false;
			if (Slot == 0)
			{
				B->SetContentReadySignature(OpenSignature);
			}
			// Mid-carry the held picture stays up until TickCarry lands on this one. Content a tier had given up on is
			// ready from then: before, the surface would show the held picture where the page draws its own.
			const bool bShowsHeld = CarrySeconds >= 0.0 && HeldTexture.IsValid() && Brush.GetResourceObject() == HeldTexture.Get();
			if (!bShowsHeld || !B->IsSurfaceInSlotFailed(Slot))
			{
				ReportSlotState(true);
			}
			UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media ready: %ls via %ls",
				*FPaths::GetCleanFilename(PlayFile), *Player->GetPlayerName().ToString());
		}
	}

	// The swapped-to file is open: put the time and play state back.
	// bHasPicture is still latched from the source mid-swap, so the TMV's own
	// video track is what says it is open.
	if (RestoreSeconds >= 0.0 && Player->IsReady() && Player->GetNumTracks(EMediaPlayerTrack::Video) > 0)
	{
		const double Seconds = RestoreSeconds;
		RestoreSeconds = -1.0;
		bSwapping = false;
		// Seeks on the new file land at their own pace.
		ResyncLead = 0.0;
		bWantsPlaying = bRestorePlaying;
		SeekTo(Seconds);
		if (bWantsPlaying)
		{
			ParkedSeconds = -1.0;
			Player->Play();
		}
		else
		{
			Player->Pause();
		}
		UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media now plays %ls via %ls, back at %.3fs",
			*FPaths::GetCleanFilename(PlayFile), *Player->GetPlayerName().ToString(), Seconds);
	}

	// The player that opened the source, whichever way it came up: first open, or
	// a fall-back from a cached TMV after the clip had reported. A transcode reads
	// the source with it, since UE's own pick can be a player that refuses the file.
	if (!bPlayingTmv && !bSwapping && SourcePlayerName.IsNone() && Player->IsReady())
	{
		SourcePlayerName = Player->GetPlayerName();
	}

	TickCarry(FVector2D(SurfaceSize));

	if (bTmvRequested && bReported && !bSwapping)
	{
		bTmvRequested = false;
		if (!bPlayingTmv)
		{
			RequestTmv();
		}
	}

	if (!bSwapping)
	{
		TickSeekProbe();
	}

	if (bReported && !bLive && !bSwapping && !bPlayingTmv && !bTmvBroken && CarrySeconds < 0.0
		&& FUnrealCanvasPunchTmvCache::GetState(OpenFile) == FUnrealCanvasPunchTmvCache::EState::Ready)
	{
		SwapToTmv();
		return true;
	}

	if (Slot == 1 && bReported && !bSwapping && CarrySeconds < 0.0)
	{
		FollowLeader();
	}

	if (IsGrouped())
	{
		if (bReported && !bSwapping && CarrySeconds < 0.0)
		{
			FollowGroup(*B);
		}
		else
		{
			WaitForGroup(*B);
		}
	}

	if (bReported && !bSwapping && CarrySeconds < 0.0)
	{
		TickRange();
	}

	// An autoplaying surface (a compare grid's tile) runs on its own, as the
	// page's own autoplaying video did. Nothing pauses it but a new file. A
	// wipe's B side follows A instead, and a grouped clip its group.
	if (Slot != 1 && bSurfaceAutoplay && !IsGrouped() && bReported && !bSwapping && CarrySeconds < 0.0 && !bWantsPlaying)
	{
		SetPlaying(true);
	}

	// The 3D tier writes this slot's state too, while the surface shows a mesh,
	// and a hidden viewport can land a late write after the switch to this clip.
	if (Slot >= 2 && !B->IsSlotHeldBy(Slot, ClientId))
	{
		ReportSlotState(bSlotReady);
	}

	// Measured only while the picture should be moving on its own: not while it waits for its sound, reopens
	// on a TMV or lands a carried pass.
	const bool bPictureMoving = bWantsPlaying && bReported && !bSwapping && CarrySeconds < 0.0 && Player->IsPlaying()
		&& !IsHeldForSound();
	const double MeterFrameSeconds = KnownFps > 0.0f ? 1.0 / KnownFps : 0.0;
	if (FrameMeter.Tick(Player->GetTime().GetTicks(), bPictureMoving, MeterFrameSeconds))
	{
		UE_LOGF(LogUnrealCanvasPunchMedia, Verbose, "punch media hitch: %.0f ms without a new picture at %.3fs, %d frame(s) skipped, over %d editor ticks (longest %.0f ms) (%ls)",
			FrameMeter.GetLastGapSeconds() * 1000.0, Player->GetTime().GetTotalSeconds(), FrameMeter.GetLastSkipped(),
			FrameMeter.GetLastGapTicks(), FrameMeter.GetLastGapLongestTickSeconds() * 1000.0, *FPaths::GetCleanFilename(PlayFile));
	}
	// Diagnostic while a picture is late (Verbose): whether its frame had reached the player at all. A frame the
	// facade processed but did not show is a display problem; one it never got is the decoder or the loader.
	if (bPictureMoving && MeterFrameSeconds > 0.0 && FrameMeter.GetCurrentWaitSeconds() > 2.0 * MeterFrameSeconds)
	{
		if (!bStallReported)
		{
			bStallReported = true;
			const TRange<FMediaTimeStamp> Processed = Player->GetPlayerFacade()->GetLastProcessedVideoSampleTimeRange();
			UE_LOGF(LogUnrealCanvasPunchMedia, Verbose, "punch media stall: showing %.3fs for %.0f ms, newest frame processed %.3f..%.3fs, rate %.2f, state playing=%d",
				Player->GetTime().GetTotalSeconds(), FrameMeter.GetCurrentWaitSeconds() * 1000.0,
				Processed.HasLowerBound() ? Processed.GetLowerBoundValue().Time.GetTotalSeconds() : -1.0,
				Processed.HasUpperBound() ? Processed.GetUpperBoundValue().Time.GetTotalSeconds() : -1.0,
				Player->GetRate(), Player->IsPlaying() ? 1 : 0);
		}
	}
	else
	{
		bStallReported = false;
	}

	// Intent is enforced every tick rather than parked once. A frame only arrives
	// while the player runs, so the surface necessarily starts playing and must
	// then be stopped -- and a one-shot Pause() is accepted while the media is
	// still opening and then undone when PlayOnOpen completes. Not before the
	// first frame is in the texture (bReported), or a decoder slower than one
	// tick never delivers it. A swap is parked by its restore.
	if (!bWantsPlaying && Player->IsPlaying() && bReported && !bSwapping)
	{
		Player->Pause();
	}

	return true;
}

void SUnrealCanvasHolePunchMedia::OpenFor(const FString& InFile, const FString& InSignature, bool bInLive)
{
	OpenSignature = InSignature;
	OpenFile = InFile;
	RotationCCW = 0;
	AppliedRangeStart = UnrealCanvasPunchMediaDefs::OpenedRangeStart;
	bRangeHeld = false;
	AppliedWindow = TRange<FTimespan>::Empty();
	ResyncLead = 0.0;
	LastResyncAt = 0.0;
	bLastAimClean = false;
	bHeldAtEnd = false;
	LeadIn = FUnrealCanvasPunchLeadIn();
	bLeadIn = false;
	ReportSlotState(false);
	SeekProbeStart = 0.0;
	SeekSamples.Reset();
	bSeekVerdict = false;
	KnownDuration = 0.0;
	KnownFps = 0.0f;
	bSwapping = false;
	bTmvBroken = false;
	RestoreSeconds = -1.0;
	SourcePlayerName = NAME_None;
	bHasPicture = false;
	bWantsPlaying = false;
	ParkedSeconds = -1.0;
	bReported = false;
	bFailed = false;
	bLive = bInLive;

	if (bLive)
	{
		OpenLive(InFile);
		return;
	}

	if (InFile.IsEmpty() || !FPaths::FileExists(InFile))
	{
		Fail(TEXT("no file at that path"));
		return;
	}
	// Box headers and two small fields, remembered per file version.
	RotationCCW = UnrealCanvasPunchVideoRotation::ReadDegreesCCW(InFile);

	Player.Reset(NewObject<UMediaPlayer>(GetTransientPackage(), NAME_None, RF_Transient));

	// Frames only arrive while the player is running, so the first frame is a real
	// decoded frame: play, take it, and let Reconcile park the player.
	Player->PlayOnOpen = true;

	Texture.Reset(NewObject<UMediaTexture>(GetTransientPackage(), NAME_None, RF_Transient));
	// Without this the texture blanks to the clear colour the moment playback
	// stops, which would drop the parked frame this whole feature exists to show.
	Texture->AutoClear = false;
	Texture->NewStyleOutput = true;
	Texture->SetMediaPlayer(Player.Get());
	Texture->UpdateResource();

	SourceHasSound.Reset();
	bRetrySoundOnPlay = false;
	Sound = MakeUnique<FUnrealCanvasPunchSound>();
	Sound->Attach(Player.Get());

	// A clip transcoded in an earlier session opens as its TMV straight away.
	const FString Tmv = FUnrealCanvasPunchTmvCache::FindReady(InFile);
	bPlayingTmv = !Tmv.IsEmpty();
	PlayFile = bPlayingTmv ? Tmv : InFile;
	BuildCandidates(PlayFile);

	if (!OpenWithNextPlayer())
	{
		if (bPlayingTmv)
		{
			FallBackToSource();
		}
		else
		{
			Fail(TEXT("no player accepted the file"));
		}
	}
}

void SUnrealCanvasHolePunchMedia::OpenLive(const FString& InUniqueName)
{
	bPlayingTmv = false;
	PlayFile = InUniqueName;
	PlayerCandidates.Reset();
	NextCandidate = 0;
	Sound.Reset();
	Companion.Reset();
	SourceHasSound = false;

	if (InUniqueName.IsEmpty())
	{
		Fail(TEXT("no shared memory name"));
		return;
	}

#if WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA
	// A feed that failed stays with the surfaces still holding it; this one opens a new one.
	if (const TWeakPtr<FUnrealCanvasPunchLiveFeed>* Found = GLiveFeeds.Find(InUniqueName))
	{
		LiveFeed = Found->Pin();
		if (LiveFeed.IsValid() && LiveFeed->Player->HasError())
		{
			LiveFeed.Reset();
		}
	}
	const bool bShared = LiveFeed.IsValid();
	if (!bShared)
	{
		const TSharedRef<FUnrealCanvasPunchLiveFeed> Feed = MakeShared<FUnrealCanvasPunchLiveFeed>();
		Feed->Player.Reset(NewObject<UMediaPlayer>(GetTransientPackage(), NAME_None, RF_Transient));
		Feed->Player->PlayOnOpen = true;
		Feed->Texture.Reset(NewObject<UMediaTexture>(GetTransientPackage(), NAME_None, RF_Transient));
		Feed->Texture->AutoClear = false;
		Feed->Texture->NewStyleOutput = true;
		Feed->Texture->SetMediaPlayer(Feed->Player.Get());
		Feed->Texture->UpdateResource();

		// Freerun shows the newest frame the sender has, whatever the two processes' frame rates.
		USharedMemoryMediaSource* Source = NewObject<USharedMemoryMediaSource>(GetTransientPackage(), NAME_None, RF_Transient);
		Source->UniqueName = InUniqueName;
		Source->Mode = ESharedMemoryMediaSourceMode::Freerun;
		if (!Feed->Player->OpenSource(Source))
		{
			Fail(TEXT("SharedMemoryMedia would not open the name"));
			return;
		}

		for (auto It = GLiveFeeds.CreateIterator(); It; ++It)
		{
			if (!It->Value.IsValid())
			{
				It.RemoveCurrent();
			}
		}
		GLiveFeeds.Add(InUniqueName, Feed);
		LiveFeed = Feed;
	}
	Player.Reset(LiveFeed->Player.Get());
	Texture.Reset(LiveFeed->Texture.Get());

	bWantsPlaying = true;
	OpenDeadline = FPlatformTime::Seconds() + UnrealCanvasPunchMediaDefs::OpenTimeoutSeconds;
	UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media opening live '%ls'%ls", *InUniqueName, bShared ? TEXT(", shared") : TEXT(""));
#else
	// GetViewKinds offers no live kind here (FUnrealCanvasViewportSharedOutput::IsSupported).
	Fail(TEXT("SharedMemoryMedia is not built for this platform"));
#endif
}

void SUnrealCanvasHolePunchMedia::BuildCandidates(const FString& File)
{
	PlayerCandidates = CandidatePlayersFor(File);
	NextCandidate = 0;
}

namespace UnrealCanvasPunchVideoDecode
{
	/**
	 * Turns on Electra's D3D12 decoding of H.264 and HEVC, and says whether it is
	 * on. Without it Electra and Protron decode those through Media Foundation,
	 * and a paused seek takes several times longer. It is off by default for the
	 * range of GPUs and drivers a game ships to; the editor takes that risk. A
	 * value set by a project or the command line is left alone. The decoder loads
	 * with ElectraPlayer, after this module, so this runs at the first open.
	 */
	static bool UseD3D12()
	{
		IConsoleManager& Console = IConsoleManager::Get();
		IConsoleVariable* DoNotUse = Console.FindConsoleVariable(TEXT("ElectraDecoders.bDoNotUseD3D12Video"));
		const IConsoleVariable* Disabled = Console.FindConsoleVariable(TEXT("ElectraDecoders.bDisableD3D12Video"));
		if (!DoNotUse || !Disabled || !GDynamicRHI || RHIGetInterfaceType() != ERHIInterfaceType::D3D12)
		{
			return false;
		}
		if (GIsEditor && (DoNotUse->GetFlags() & ECVF_SetByMask) == ECVF_SetByConstructor)
		{
			DoNotUse->Set(false, ECVF_SetByCode);
			UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media: D3D12 video decoding on");
		}
		return !DoNotUse->GetBool() && !Disabled->GetBool();
	}
}

TArray<FName> SUnrealCanvasHolePunchMedia::CandidatePlayersFor(const FString& File)
{
	// Matroska and WebM say nothing about the codecs inside, and no one player
	// decodes all of them. WebMMedia takes VP8/VP9/AV1 with Vorbis/Opus and turns
	// anything else down at open. Electra takes H.264/AAC too, but on a WebM it
	// can open, report a bitrate and never advance, with no error. So WebMMedia
	// goes first and its refusal is what hands the file on. MP4 and QuickTime go
	// to Protron, Electra's player for local files, which seeks fastest when the
	// GPU decodes. Through Media Foundation it seeks slower than Electra, so then
	// Electra goes first. A TMV is ImgMedia's. NAME_None, UE's own choice, is
	// always last, and a player that is not installed is skipped.
	TArray<FName> Candidates;
	TArray<const TCHAR*, TInlineAllocator<2>> Named;
	const FString Extension = FPaths::GetExtension(File, /*bIncludeDot*/ false).ToLower();
	if (Extension == TEXT("webm") || Extension == TEXT("mkv"))
	{
		Named = {TEXT("WebMMedia"), TEXT("ElectraPlayer")};
	}
	else if (Extension == TEXT("mp4") || Extension == TEXT("m4v") || Extension == TEXT("mov"))
	{
		if (UnrealCanvasPunchVideoDecode::UseD3D12())
		{
			Named = {TEXT("ElectraProtron"), TEXT("ElectraPlayer")};
		}
		else
		{
			Named = {TEXT("ElectraPlayer")};
		}
	}
	else if (FUnrealCanvasPunchTmvCache::IsTmv(File))
	{
		Named = {TEXT("ImgMedia")};
	}

	const IMediaModule* MediaModule = FModuleManager::GetModulePtr<IMediaModule>(TEXT("Media"));
	for (const TCHAR* Name : Named)
	{
		if (MediaModule && MediaModule->GetPlayerFactory(FName(Name)))
		{
			Candidates.Add(FName(Name));
		}
	}
	Candidates.Add(NAME_None);
	return Candidates;
}

void SUnrealCanvasHolePunchMedia::RequestTmv()
{
	// Asked for again: a TMV rebuilt after a broken one may swap in.
	bTmvBroken = false;
	bSeekVerdict = true;
	SeekProbeStart = 0.0;
	FUnrealCanvasPunchTmvCache::Request(OpenFile, SourcePlayerName, /*bRetryFailed*/ true);
}

void SUnrealCanvasHolePunchMedia::SwapToTmv()
{
	const FString Tmv = FUnrealCanvasPunchTmvCache::FindReady(OpenFile);
	if (Tmv.IsEmpty() || !Player.IsValid())
	{
		return;
	}

	RestoreSeconds = CurrentSeconds();
	bRestorePlaying = bWantsPlaying;
	bSwapping = true;
	bPlayingTmv = true;
	PlayFile = Tmv;
	UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media swapping to %ls at %.3fs", *Tmv, RestoreSeconds);

	// The TMV has no sound. The source player keeps playing for it, and the TMV opens in a new player.
	if (IsAudible() && SourceHasSound.Get(false))
	{
		Companion = MakeUnique<FUnrealCanvasPunchSoundCompanion>();
		Companion->Adopt(MoveTemp(Player), MoveTemp(Sound));
		Player.Reset(NewObject<UMediaPlayer>(GetTransientPackage(), NAME_None, RF_Transient));
		Texture->SetMediaPlayer(Player.Get());
		Sound = MakeUnique<FUnrealCanvasPunchSound>();
		Sound->Attach(Player.Get());
	}

	BuildCandidates(PlayFile);
	if (!OpenWithNextPlayer())
	{
		FallBackToSource();
	}
}

void SUnrealCanvasHolePunchMedia::FallBackToSource()
{
	UE_LOGF(LogUnrealCanvasPunchMedia, Warning, "punch media: %ls would not open, back to %ls", *PlayFile, *OpenFile);
	Companion.Reset();
	FUnrealCanvasPunchTmvCache::Invalidate(OpenFile);
	bTmvBroken = true;
	bPlayingTmv = false;
	PlayFile = OpenFile;
	// A restore still pending from the swap applies to the source instead.
	bSwapping = RestoreSeconds >= 0.0;

	BuildCandidates(PlayFile);
	if (!OpenWithNextPlayer())
	{
		bSwapping = false;
		Fail(TEXT("no player accepted the file"));
	}
}

namespace UnrealCanvasPunchMediaOpen
{
	/** A TMV plays through ImgMedia, whose default cache fills about 1 GB with frames, three quarters of them ahead
	 *  of the playhead. At 4K that stutters. Its look-ahead cache (the smart cache a Media Plate uses) keeps only a
	 *  short window ahead, and plays smoothly. */
	static TAutoConsoleVariable<float> CVarTmvLookAhead(
		TEXT("UnrealCanvas.HolePunch.TmvLookAhead"), 0.2f,
		TEXT("Seconds of frames ImgMedia keeps decoded ahead of a playing TMV (its look-ahead cache, as a Media Plate uses). ")
		TEXT("0 uses ImgMedia's memory-sized cache instead. Read when a TMV opens."));

	/** Opens File in Player, a TMV with the look-ahead cache. ImgMedia reads the mip selection registered for
	 *  ViewTexture (FUnrealCanvasPunchTileVisibilityProvider), also one registered after the open. Without the look-ahead
	 *  the file opens without options, and ImgMedia finds a registration that is in place when it opens. */
	static bool Open(UMediaPlayer& Player, const FString& File, const UMediaTexture* ViewTexture)
	{
		const float LookAhead = CVarTmvLookAhead.GetValueOnGameThread();
		if (!FUnrealCanvasPunchTmvCache::IsTmv(File) || LookAhead <= 0.f)
		{
			return Player.OpenFile(File);
		}
		UFileMediaSource* Source = NewObject<UFileMediaSource>(GetTransientPackage(), NAME_None, RF_Transient);
		Source->SetFilePath(File);
		FMediaPlayerOptions Options;
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheEnabled(), FVariant(true));
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheTimeToLookAhead(), FVariant(LookAhead));
		if (ViewTexture)
		{
			Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ViewMediaTexture(), FVariant(FSoftObjectPath(ViewTexture).ToString()));
		}
		return Player.OpenSourceWithOptions(Source, Options);
	}
}

bool SUnrealCanvasHolePunchMedia::OpenWithNextPlayer()
{
	// A reopened player (a TMV swap, a fall-back, the next candidate) has no
	// trim window until TickRange hands it one, and plays at 1x until asked.
	AppliedWindow = TRange<FTimespan>::Empty();
	TrimRate = 1.0f;
	bCanTrimRate.Reset();
	bGroupDriftValid = false;
	LeadIn.Cancel();
	// A TMV opens with its texture registered, and the source a fall-back reopens without.
	ReconcileMipSelect();
	while (NextCandidate < PlayerCandidates.Num())
	{
		const FName Candidate = PlayerCandidates[NextCandidate++];
		const FString Label = Candidate.IsNone() ? FString(TEXT("UE's choice")) : Candidate.ToString();

		// Close first: a player that opened and then failed still holds the file.
		// A swap keeps the picture up: the texture holds the last frame.
		Player->Close();
		if (!bSwapping)
		{
			bHasPicture = false;
		}
		Player->SetDesiredPlayerName(Candidate);
		if (!UnrealCanvasPunchMediaOpen::Open(*Player, PlayFile, Texture.Get()))
		{
			UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media: %ls declined %ls", *Label, *PlayFile);
			continue;
		}

		// Matches the web player, which loops while playing. A grouped clip's
		// group wraps it instead.
		ApplyLooping();

		OpenDeadline = FPlatformTime::Seconds() + UnrealCanvasPunchMediaDefs::OpenTimeoutSeconds;
		UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media opening with %ls: %ls", *Label, *PlayFile);
		return true;
	}
	return false;
}

void SUnrealCanvasHolePunchMedia::Close(bool bKeepHeldPicture)
{
	DetachSound();
	if (!bKeepHeldPicture)
	{
		ReleaseHeld();
	}
	ClosePlayer();
	MipRegistration.Reset();

	// The brush must let go before the texture does: it holds a bare UObject
	// pointer, and a brush aimed at a collected texture is a crash. A held
	// picture keeps it: the brush is on the held texture, not this one.
	if (!bKeepHeldPicture)
	{
		Brush.SetResourceObject(nullptr);
		if (PlanPicture.IsValid())
		{
			PlanPicture->ReleaseBlend();
		}
	}
	Texture.Reset();
	Player.Reset();
	CarrySeconds = -1.0;
	TrimRate = 1.0f;
	bGroupDriftValid = false;
	bLeadIn = false;
	LeadIn.Cancel();

	// The slot is free for the other tier (an extra surface turned 3D).
	if (UUnrealCanvasHolePunchBinding* B = Binding.Get(); B && Slot >= 2 && !OpenSignature.IsEmpty())
	{
		B->ClearSlotContentState(Slot, ClientId);
	}
	// Its last report said ready. While the rect still names the surface, the
	// group waits for it to report again.
	if (UUnrealCanvasHolePunchBinding* B = Binding.Get(); B && IsGrouped())
	{
		B->ForgetGroupMember(Slot, ClientId);
	}
	GroupStartSeq = 0;
	OpenSignature.Reset();
	OpenFile.Reset();
	PlayFile.Reset();
	RotationCCW = 0;
	SeekProbeStart = 0.0;
	SeekSamples.Reset();
	bSeekVerdict = false;
	bTmvRequested = false;
	bPlayingTmv = false;
	bSwapping = false;
	bTmvBroken = false;
	RestoreSeconds = -1.0;
	SourcePlayerName = NAME_None;
	bHasPicture = false;
	bWantsPlaying = false;
	ParkedSeconds = -1.0;
	bReported = false;
	bFailed = false;
	bHeldAtEnd = false;
	bRangeHeld = false;
	AppliedWindow = TRange<FTimespan>::Empty();
}

void SUnrealCanvasHolePunchMedia::ReportFailed(const TCHAR* Reason)
{
	bFailed = true;

	UE_LOGF(LogUnrealCanvasPunchMedia, Warning, "punch media failed: %ls (%ls)", *OpenFile, Reason);

	UUnrealCanvasHolePunchBinding* B = Binding.Get();
	if (B && Slot == 0)
	{
		B->SetContentFailedSignature(OpenSignature);
	}
	ReportSlotFailed();
}

void SUnrealCanvasHolePunchMedia::Fail(const TCHAR* Reason)
{
	ReportFailed(Reason);

	DetachSound();

	// The player is dropped but the signature is kept, so Reconcile does not
	// reopen the same dead file every frame. The web reaches a playable state on
	// its own once the WebM proxy lands: that is a different marker file, so a new
	// signature, so a fresh open.
	ClosePlayer();
	MipRegistration.Reset();
	ReleaseHeld();
	CarrySeconds = -1.0;
	Brush.SetResourceObject(nullptr);
	Texture.Reset();
	Player.Reset();
}

void SUnrealCanvasHolePunchMedia::ReleaseHeld()
{
	// A handed-over live feed is the held picture and the open one at once: the brush stays on it.
	if (HeldTexture.IsValid() && Brush.GetResourceObject() == HeldTexture.Get() && HeldTexture.Get() != Texture.Get())
	{
		Brush.SetResourceObject(nullptr);
	}
	CloseHeldPlayer();
	HeldMipRegistration.Reset();
	HeldTexture.Reset();
	HeldPlayer.Reset();
	HeldRotationCCW = 0;
}

void SUnrealCanvasHolePunchMedia::ClosePlayer()
{
	if (Player.IsValid() && !LiveFeed.IsValid())
	{
		Player->Close();
	}
	LiveFeed.Reset();
}

void SUnrealCanvasHolePunchMedia::CloseHeldPlayer()
{
	if (HeldPlayer.IsValid() && !HeldLiveFeed.IsValid())
	{
		HeldPlayer->Close();
	}
	HeldLiveFeed.Reset();
}

void SUnrealCanvasHolePunchMedia::HandOverTo(SUnrealCanvasHolePunchMedia& Next)
{
	if (bReported && Player.IsValid() && Texture.IsValid() && Brush.GetResourceObject() == Texture.Get())
	{
		FPendingCarry Carry;
		Carry.Files.Add(OpenFile);
		Carry.Seconds = CurrentSeconds();
		Carry.bPlaying = PlayingIntent();
		Carry.At = FPlatformTime::Seconds();
		Next.PendingCarry = MoveTemp(Carry);

		DetachSound();
		// A live feed plays on for every surface showing it, and the successor opens the same one.
		if (!LiveFeed.IsValid())
		{
			Player->Pause();
		}
		Next.HeldPlayer.Reset(Player.Get());
		Next.HeldTexture.Reset(Texture.Get());
		Next.HeldLiveFeed = MoveTemp(LiveFeed);
		Next.HeldRotationCCW = ShownRotationCCW();
		Next.Brush.SetResourceObject(Texture.Get());
		Next.Brush.ImageSize = Brush.ImageSize;
		// The held picture shows as this one did until the successor follows the group itself.
		Next.bInWindow = bInWindow;
		Next.PictureOpacity = PictureOpacity;
		// The successor draws the held picture now, at its own size once it has painted: its provider takes over
		// the texture's mip selection, from this tier's size until then. Registered there before it is dropped here.
		if (MipRegistration.IsActive())
		{
			Next.MipProvider->SetInputs(MipProvider->GetInputs());
			Next.HeldMipRegistration.Register(Texture.Get(), Next.MipProvider.ToSharedRef());
			MipRegistration.Reset();
		}
		Player.Reset();
		Texture.Reset();
	}
	Next.StillSignature = MoveTemp(StillSignature);
	Next.StillTexture = MoveTemp(StillTexture);
	Next.StillBrush = StillBrush;
	Next.StillLoad = MoveTemp(StillLoad);
	ReleaseStill();
	Close();
}

void SUnrealCanvasHolePunchMedia::TickCarry(const FVector2D& SurfaceSize)
{
	if (CarrySeconds < 0.0)
	{
		return;
	}

	// Until the new file has its first frame the old picture stays up, however
	// long the open takes; Fail() ends the hold if it never opens.
	if (!bReported)
	{
		return;
	}
	if (!bCarrySeekIssued)
	{
		bCarrySeekIssued = true;
		CarrySeekIssuedAt = FPlatformTime::Seconds();
		// A live picture has no time to go to, and its feed plays for every surface showing it.
		if (bLive)
		{
			return;
		}
		SetPlaying(bCarryPlaying);
		SeekTo(CarrySeconds);
		// Land on where the seek actually goes: SeekTo keeps off the clip's end,
		// and a carried time at or past a shorter file's end would never match.
		if (ParkedSeconds >= 0.0)
		{
			CarrySeconds = ParkedSeconds;
		}
		return;
	}
	const bool bTimedOut = FPlatformTime::Seconds() - CarrySeekIssuedAt > UnrealCanvasPunchMediaDefs::CarryTimeoutSeconds;

	bool bLanded = bLive;
	if (!bLanded && Player.IsValid())
	{
		// A paused player's clock stays put until the seek lands, as the seek
		// probe relies on too. A playing one runs on from where it landed.
		const double FrameSeconds = KnownFps > 0.0f ? 1.0 / KnownFps : 1.0 / 24.0;
		const double Time = Player->GetTime().GetTotalSeconds();
		bLanded = bCarryPlaying ? Time >= CarrySeconds - FrameSeconds : FMath::Abs(Time - CarrySeconds) <= FrameSeconds;
	}
	if (bLanded)
	{
		++CarryTicksSinceLanded;
	}
	if (CarryTicksSinceLanded < 1 && !bTimedOut)
	{
		return;
	}

	UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media carried %ls to %.3fs in %.0f ms%ls",
		*FPaths::GetCleanFilename(OpenFile), CarrySeconds, (FPlatformTime::Seconds() - CarryStartedAt) * 1000.0,
		bLanded ? TEXT("") : TEXT(" (timed out)"));
	CarrySeconds = -1.0;
	if (Texture.IsValid() && SurfaceSize.X > 2.0 && SurfaceSize.Y > 2.0)
	{
		Brush.SetResourceObject(Texture.Get());
		Brush.ImageSize = FVector2f(SurfaceSize);
	}
	ReleaseHeld();
	// The new picture is what shows now: content held back from reading ready over the held one (Reconcile) is.
	if (!bSlotReady && !bFailed)
	{
		ReportSlotState(true);
	}
}

void SUnrealCanvasHolePunchMedia::SetPlaying(bool bPlay)
{
	// A live picture always plays: its feed plays for every surface showing it.
	if (!Player.IsValid() || bLive)
	{
		return;
	}
	if (bPlay)
	{
		bRetrySoundOnPlay = false;
	}
	if (bSwapping)
	{
		bRestorePlaying = bPlay;
		return;
	}

	bWantsPlaying = bPlay;
	ParkedSeconds = -1.0;
	// Play and Pause set the rate: TrimDrift starts again from 1. A start of
	// another kind is no lead-in measurement (FollowGroup begins one after this).
	TrimRate = 1.0f;
	bGroupDriftValid = false;
	LeadIn.Cancel();
	if (!bReported)
	{
		// Still opening: PlayOnOpen runs the player to its first frame, and
		// Reconcile parks it there unless this asked for playback.
		return;
	}
	if (bPlay)
	{
		// With a companion, the sound starts first and the picture joins it (FUnrealCanvasPunchSoundCompanion).
		if (!SoundLeads())
		{
			Player->Play();
		}
	}
	else
	{
		Player->Pause();
	}
}

double SUnrealCanvasHolePunchMedia::CurrentSeconds() const
{
	if (CarrySeconds >= 0.0)
	{
		return CarrySeconds;
	}
	if (bSwapping && RestoreSeconds >= 0.0)
	{
		return RestoreSeconds;
	}
	if (!bWantsPlaying)
	{
		return ParkedSeconds >= 0.0 ? ParkedSeconds : PausedClockSeconds();
	}
	return Player.IsValid() ? Player->GetTime().GetTotalSeconds() : 0.0;
}

double SUnrealCanvasHolePunchMedia::PausedClockSeconds() const
{
	// The player's clock can sit up to a frame off the picture once paused: a
	// playing player shows the sample that best covers the engine frame ahead.
	const int64 Shown = ShownFrameIndex();
	if (Shown != INDEX_NONE)
	{
		return (double(Shown) + 0.5) / KnownFps;
	}
	return Player.IsValid() ? Player->GetTime().GetTotalSeconds() : 0.0;
}

void SUnrealCanvasHolePunchMedia::FollowLeader()
{
	const TSharedPtr<SUnrealCanvasHolePunchMedia> Leader = GetLive(0);
	if (!Leader.IsValid() || !Leader->Player.IsValid() || !Leader->bReported || !Player.IsValid())
	{
		return;
	}

	// A leader whose picture waits for its sound is not moving yet. Started with it, B would run ahead and be
	// pulled back.
	const bool bLeaderPlaying = Leader->PlayingIntent() && !Leader->IsHeldForSound();

	const double FrameSeconds = KnownFps > 0.0f ? 1.0 / KnownFps : 1.0 / 24.0;
	// A Merge preview's shorter foreground that loops, as the run's does.
	const bool bLoop = Plan.IsSet() && Plan->bLoop && KnownDuration > 0.0;
	const double LastFrame = KnownDuration > 0.0 ? LastFrameSeconds() : TNumericLimits<double>::Max();
	// B loops on its own, so it stops a little before its end, before its player wraps it.
	const double StopAt = KnownDuration > 0.0
		? KnownDuration - FTimespan(UnrealCanvasPunchMediaDefs::EndMarginTicks).GetTotalSeconds()
		: TNumericLimits<double>::Max();
	double Target = Leader->CurrentSeconds();
	bool bPastEnd = false;
	if (bLoop)
	{
		// Off the clip's end like any seek, or B parks short of it and seeks again.
		Target = FMath::Min(FMath::Fmod(Target, KnownDuration), LastFrame);
	}
	else if (Target > StopAt)
	{
		// A shorter B holds its last frame, or disappears for a Merge preview
		// that says so. It waits there while A plays on, since its own player
		// would loop it.
		Target = LastFrame;
		bPastEnd = true;
	}
	bHeldAtEnd = bPastEnd;
	const bool bPlay = bLeaderPlaying && !bPastEnd;
	if (bPlay != bWantsPlaying)
	{
		SetPlaying(bPlay);
	}

	// A seek in flight: the clock still shows the frame before it.
	if (Player->GetPlayerFacade()->IsSeeking())
	{
		return;
	}

	// How far B is behind, the short way round a loop.
	double Behind = Target - CurrentSeconds();
	if (bLoop)
	{
		Behind = FMath::Fmod(Behind + 1.5 * KnownDuration, KnownDuration) - 0.5 * KnownDuration;
	}
	const double Drift = FMath::Abs(Behind);

	if (!bPlay)
	{
		if (Drift > 0.5 * FrameSeconds)
		{
			SeekTo(Target);
		}
		return;
	}

	PullBack(Target, Behind, bLoop, LastFrame, FrameSeconds);
}

void SUnrealCanvasHolePunchMedia::PullBack(double Target, double Behind, bool bLoop, double LastFrame, double FrameSeconds)
{
	const double Drift = FMath::Abs(Behind);
	const double Now = FPlatformTime::Seconds();
	if (Drift > 3.0 * FrameSeconds && Now - LastResyncAt > 1.0)
	{
		// Two players drift apart while running. Pulled back at most once a
		// second, so a slow seek does not turn into a stream of them. A seek
		// lands as late as it takes, so the pull aims that far ahead, learned
		// from where the last one landed. Aimed at the target itself, B landed
		// behind every time and was pulled back every second, which stutters.
		// Only a recent resync that aimed where it meant to, off by about a
		// seek's time, says how late seeks land: a wrap or a jump of A does not.
		if (bLastAimClean && Now - LastResyncAt < UnrealCanvasPunchMediaDefs::ResyncLearnSeconds
			&& Drift <= UnrealCanvasPunchMediaDefs::MaxResyncLeadSeconds + 3.0 * FrameSeconds)
		{
			ResyncLead = FMath::Clamp(ResyncLead + Behind, 0.0, UnrealCanvasPunchMediaDefs::MaxResyncLeadSeconds);
		}
		LastResyncAt = Now;
		const double Ahead = Target + ResyncLead;
		const double Aim = FMath::Min(bLoop ? FMath::Fmod(Ahead, KnownDuration) : Ahead, LastFrame);
		bLastAimClean = Aim == Ahead;
		UE_LOGF(LogUnrealCanvasPunchMedia, Verbose, "punch media resync %ls: %.0f ms %ls, aimed %.0f ms ahead",
			*FPaths::GetCleanFilename(OpenFile), Drift * 1000.0, Behind > 0.0 ? TEXT("behind") : TEXT("ahead"), ResyncLead * 1000.0);
		Player->Scrub(FTimespan::FromSeconds(Aim));
		// The clip jumps: its drift is read afresh, and a start being measured is not.
		bGroupDriftValid = false;
		LeadIn.Cancel();
	}
}

void SUnrealCanvasHolePunchMedia::FollowGroup(UUnrealCanvasHolePunchBinding& B)
{
	FUnrealCanvasPunchSyncGroup::FClock Clock;
	const bool bHasClock = B.GetGroupClock(Group, Clock);
	// Even before the clip's length is known: its first frame can come before it,
	// and must not show outside the clip's window.
	if (bHasClock)
	{
		UpdateTimelineState(Clock.Time);
	}
	if (KnownDuration <= 0.0)
	{
		// No length yet: the group cannot place this clip, and waits for it.
		ReportGroupIdle(B);
		return;
	}
	if (!bHasClock)
	{
		// No surface names the group this moment (a React remount, or this
		// surface's own group dropped for a frame): the clip carries on as it is,
		// and its last report stands for when the surfaces are back.
		return;
	}
	using EPhase = FUnrealCanvasPunchSyncGroup::EPhase;

	const double Now = FPlatformTime::Seconds();
	const double FrameSeconds = KnownFps > 0.0f ? 1.0 / KnownFps : 1.0 / 24.0;
	const double LastFrame = LastFrameSeconds();
	// The part of the clip its window plays, all of it without one: the clip leads
	// in, parks and runs out against its ends.
	const double ClipStart = bHasGroupWindow ? FMath::Clamp(GroupWindowStart + GroupOffset, 0.0, LastFrame) : 0.0;
	const double ClipEnd = bHasGroupWindow ? FMath::Clamp(GroupWindowEnd + GroupOffset, ClipStart, LastFrame) : LastFrame;
	const double Target = Clock.Time + GroupOffset;
	const double Clamped = FMath::Clamp(Target, ClipStart, ClipEnd);
	const bool bPastEnd = Target > ClipEnd;
	const bool bInside = Target >= ClipStart && !bPastEnd;
	const bool bMoving = Clock.Phase != EPhase::Held;
	const double PlayerTime = Player->GetTime().GetTotalSeconds();

	// Past its end while the group plays on, a clip still playing runs out to
	// its last frame and stops there (a grouped player does not loop), rather
	// than seeking back to a frame it is about to show anyway.
	const bool bRunOut = bMoving && bPastEnd && bWantsPlaying && Player->IsPlaying() && PlayerTime < ClipEnd;

	// A clip whose time is still to come starts that much early, about as long
	// as a player takes to show its first new frame, so it is on time when its
	// time comes. Learned from how late it ran the last time. It can only start
	// on an engine frame, so on the one nearest that moment.
	if (GroupTickAt > 0.0 && Now - GroupTickAt < 0.5)
	{
		GroupTickSeconds += (Now - GroupTickAt - GroupTickSeconds) * 0.2;
	}
	GroupTickAt = Now;
	const bool bWasLeadIn = bLeadIn;
	bLeadIn = Clock.Phase == EPhase::Running && Target < ClipStart
		&& (bWasLeadIn || Target + 0.5 * GroupTickSeconds >= ClipStart - LeadIn.GetSeconds());

	const bool bPlay = bMoving && (bInside || bRunOut || bLeadIn);
	bHeldAtEnd = bPastEnd;
	if (bPlay != bWantsPlaying)
	{
		// Cancels any measurement of a start: a pause, or a start of another kind.
		SetPlaying(bPlay);
	}
	// Measured only when the lead-in runs into the clip's time with the clock
	// still running under the same Seq; anything else ends it unmeasured.
	if (bLeadIn && !bWasLeadIn)
	{
		LeadIn.Begin(Clock.Seq);
	}
	else if (bWasLeadIn && !bLeadIn && !(Clock.Phase == EPhase::Running && bInside))
	{
		LeadIn.Cancel();
	}

	FUnrealCanvasPunchSyncGroup::FReport Report = MakeGroupReport();
	Report.bReady = true;
	Report.Seq = Clock.Seq;
	Report.At = Now;

	// A seek in flight: not parked yet, and the clock still shows the frame before it.
	if (!Player->GetPlayerFacade()->IsSeeking())
	{
		if (!bPlay)
		{
			// Parked on this clip's frame of the clock: its first before it starts,
			// its last past its end. Judged by the frame on screen, which a pause
			// leaves up to a frame off the player's clock, so the picture is the
			// frame the readout names. A time within a frame's slack of the window's
			// end reads as the frame after the window, and the group holds a
			// millisecond before its end: the clip parks on the window's last frame.
			const double ParkAt = bHasGroupWindow && KnownFps > 0.0f
				? FMath::Min(Clamped, FMath::Max(ClipStart, ClipEnd - 2.0 * UnrealCanvasPunchMediaDefs::FrameSlackFrames(KnownFps) / KnownFps))
				: Clamped;
			const int64 Want = FrameIndexAt(ParkAt);
			const bool bOnFrame = Want != INDEX_NONE
				? ShownFrameIndex() == Want
				: FMath::Abs(PlayerTime - ParkAt) <= 0.5 * FrameSeconds;
			const bool bAsked = ParkedSeconds >= 0.0 && (Want != INDEX_NONE
				? FrameIndexAt(ParkedSeconds) == Want
				: FMath::Abs(ParkedSeconds - ParkAt) <= 0.5 * FrameSeconds);
			if (bOnFrame)
			{
				// The readout follows the clock inside the frame.
				ParkedSeconds = ParkAt;
				Report.bSettled = true;
			}
			else if (!bAsked)
			{
				SeekTo(ParkAt);
				GroupParkAt = Now;
			}
			else
			{
				// Asked, and another frame shows: a clip of more than about 55 fps,
				// whose paused player picks by the engine's frame, is taken as
				// parked a moment after.
				Report.bSettled = Now - GroupParkAt > UnrealCanvasPunchMediaDefs::GroupSettleSeconds;
			}
		}
		else if (Clock.Phase == EPhase::Running && !bRunOut && !bLeadIn)
		{
			// One reading is off by up to a frame (the player's clock moves in
			// frames, the group's does not): the drift is smoothed over a few ticks.
			const double Behind = Target - CurrentSeconds();
			if (!bGroupDriftValid)
			{
				GroupDrift = Behind;
				GroupDriftSince = Now;
				bGroupDriftValid = true;
			}
			else
			{
				GroupDrift += (Behind - GroupDrift) * (1.0 - FMath::Exp(-(Now - GroupDriftAt) / UnrealCanvasPunchMediaDefs::TrimSmoothingSeconds));
			}
			GroupDriftAt = Now;

			// How late a lead-in started, from the readings after its first frames
			// and before TrimDrift steps in (the mean, not the smoothed drift, which
			// still holds the start then). Only a measured lead-in learns.
			if (LeadIn.Sample(Clock.Seq, Now - GroupDriftSince, Behind))
			{
				const double Late = LeadIn.GetLastError();
				UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media %ls started %.0f ms %ls its time: leads in by %.0f ms from now on",
					*FPaths::GetCleanFilename(OpenFile), FMath::Abs(Late) * 1000.0, Late > 0.0 ? TEXT("after") : TEXT("before"), LeadIn.GetSeconds() * 1000.0);
			}

			if (FMath::Abs(Behind) > 3.0 * FrameSeconds)
			{
				SetTrimRate(1.0f);
				PullBack(Target, Behind, /*bLoop*/ false, LastFrame, FrameSeconds);
			}
			else
			{
				TrimDrift(FrameSeconds);
			}
		}
	}

	// Asked to start: tell the group once the picture moves, and how far past
	// the clock's frame it is, so the clock takes up from where its clips are.
	if (Clock.Phase == EPhase::Starting && bPlay)
	{
		if (GroupStartSeq != Clock.Seq)
		{
			GroupStartSeq = Clock.Seq;
			GroupStartFrom = PlayerTime;
		}
		Report.bAsked = true;
		Report.bMoved = PlayerTime > GroupStartFrom + 0.001;
		Report.Ahead = PlayerTime - Clamped;
	}
	B.ReportGroupMember(Group, Slot, Report);
}

void SUnrealCanvasHolePunchMedia::TrimDrift(double FrameSeconds)
{
	const double Now = FPlatformTime::Seconds();
	if (!bGroupDriftValid || Now - GroupDriftSince < UnrealCanvasPunchMediaDefs::TrimSettleSeconds)
	{
		return;
	}
	// A clip heard through its own player would sound off pitch at another rate:
	// its drift is left to PullBack. A TMV's sound plays in the companion, at 1x.
	if (IsAudible() && !bPlayingTmv)
	{
		SetTrimRate(1.0f);
		return;
	}
	// Players differ: Protron plays at 1x only, Electra and ImgMedia (a TMV) at
	// other rates too. A rate the player does not list would pause it instead.
	if (!bCanTrimRate.IsSet())
	{
		auto Supports = [this](float Rate)
		{
			return Player->SupportsRate(Rate, /*Unthinned*/ true) || Player->SupportsRate(Rate, /*Unthinned*/ false);
		};
		bCanTrimRate = Supports(1.0f + FUnrealCanvasPunchSyncGroup::TrimRateStep) && Supports(1.0f - FUnrealCanvasPunchSyncGroup::TrimRateStep);
		UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media %ls via %ls: %ls",
			*FPaths::GetCleanFilename(PlayFile), *Player->GetPlayerName().ToString(),
			bCanTrimRate.GetValue() ? TEXT("small drift trimmed by rate") : TEXT("plays at 1x only, small drift left until the next park"));
	}

	if (bCanTrimRate.GetValue())
	{
		// A player that took the rate but does not keep it is left at 1x from then on.
		if (TrimRate != 1.0f && Now - TrimRateAt > 0.5 && !FMath::IsNearlyEqual(Player->GetRate(), TrimRate, 0.01f))
		{
			UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media %ls plays at %.2f, not %.2f: drift no longer trimmed by rate",
				*FPaths::GetCleanFilename(PlayFile), Player->GetRate(), TrimRate);
			bCanTrimRate = false;
			SetTrimRate(1.0f);
			return;
		}
		SetTrimRate(FUnrealCanvasPunchSyncGroup::NextTrimRate(TrimRate, GroupDrift, FrameSeconds));
	}
	// 1x only (Protron): left alone. A seek while playing lands as late as the
	// decode from the keyframe before takes, which varies by more than the
	// drift it would fix; the next pause, seek or wrap parks the clip exactly.
}

void SUnrealCanvasHolePunchMedia::SetTrimRate(float Rate)
{
	if (!Player.IsValid() || Rate == TrimRate)
	{
		return;
	}
	if (!bWantsPlaying || !Player->IsPlaying())
	{
		// Play and Pause set the rate themselves.
		TrimRate = 1.0f;
		return;
	}
	if (Player->SetRate(Rate))
	{
		UE_LOGF(LogUnrealCanvasPunchMedia, Verbose, "punch media %ls at %.2fx (%.1f frames %ls)",
			*FPaths::GetCleanFilename(OpenFile), Rate, FMath::Abs(GroupDrift) * KnownFps, GroupDrift > 0.0 ? TEXT("behind") : TEXT("ahead"));
		TrimRate = Rate;
		TrimRateAt = FPlatformTime::Seconds();
	}
	else
	{
		bCanTrimRate = false;
		TrimRate = 1.0f;
		Player->Play();
	}
}

void SUnrealCanvasHolePunchMedia::ReportGroupIdle(UUnrealCanvasHolePunchBinding& B) const
{
	FUnrealCanvasPunchSyncGroup::FReport Report = MakeGroupReport();
	Report.bFailed = bFailed;
	B.ReportGroupMember(Group, Slot, Report);
}

void SUnrealCanvasHolePunchMedia::WaitForGroup(UUnrealCanvasHolePunchBinding& B)
{
	FUnrealCanvasPunchSyncGroup::FClock Clock;
	if (B.PeekGroupClock(Group, Clock))
	{
		UpdateTimelineState(Clock.Time);
	}
	ReportGroupIdle(B);
}

FUnrealCanvasPunchSyncGroup::FReport SUnrealCanvasHolePunchMedia::MakeGroupReport() const
{
	FUnrealCanvasPunchSyncGroup::FReport Report;
	Report.Client = ClientId;
	Report.Duration = KnownDuration;
	Report.Offset = GroupOffset;
	Report.bHasWindow = bHasGroupWindow;
	Report.WindowStart = GroupWindowStart;
	Report.WindowEnd = GroupWindowEnd;
	Report.At = FPlatformTime::Seconds();
	return Report;
}

void SUnrealCanvasHolePunchMedia::UpdateTimelineState(double GroupTime)
{
	bInWindow = FUnrealCanvasPunchSyncGroup::IsInWindow(GroupTime, bHasGroupWindow, GroupWindowStart, GroupWindowEnd);
	const double LocalSeconds = FUnrealCanvasPunchSyncGroup::LocalSecondsAt(GroupTime, bHasGroupWindow, GroupWindowStart);
	PictureOpacity = static_cast<float>(FMath::Clamp(OpacityKeys.Evaluate(LocalSeconds), 0.0, 1.0));
	GroupVolume = VolumeKeys.IsSet() ? static_cast<float>(FMath::Clamp(VolumeKeys->Evaluate(LocalSeconds), 0.0, 1.0)) : 0.0f;
}

void SUnrealCanvasHolePunchMedia::ApplyLooping()
{
	if (Player.IsValid())
	{
		Player->SetLooping(!IsGrouped());
	}
}

void SUnrealCanvasHolePunchMedia::ChangeGroup(UUnrealCanvasHolePunchBinding& B, const FString& NewGroup)
{
	B.ForgetGroupMember(Slot, ClientId);
	Group = NewGroup;
	GroupUnnamedSince = 0.0;
	GroupStartSeq = 0;
	bLeadIn = false;
	LeadIn.Cancel();
	// A clip the old group was trimming would go on playing a little fast or slow.
	ResetTrimRate();
	ApplyLooping();
}

void SUnrealCanvasHolePunchMedia::ResetTrimRate()
{
	// A paused or stopped player has rate 0, and Play sets 1 when it starts.
	if (TrimRate != 1.0f && Player.IsValid() && Player->GetRate() != 0.0f)
	{
		Player->SetRate(1.0f);
	}
	TrimRate = 1.0f;
	bGroupDriftValid = false;
}

void SUnrealCanvasHolePunchMedia::SeekTo(double Seconds)
{
	// A live picture has no time to go to.
	if (!Player.IsValid() || bLive)
	{
		return;
	}
	// A seek is not a hitch: the meter starts again from where it lands.
	FrameMeter.Reset();

	const int64 DurationTicks = Player->GetDuration().GetTicks();
	if (DurationTicks <= 0)
	{
		return;
	}

	const int64 LastTicks = FMath::Max<int64>(0, DurationTicks - FTimespan::FromSeconds(EndMarginSeconds()).GetTicks());

	// The time asked for, not its tick: one within a frame's slack of the next
	// frame's start would read as the frame before it once truncated, and
	// FollowGroup, which asked for the next, would seek again for good.
	ParkedSeconds = FMath::Clamp(Seconds, 0.0, FTimespan(LastTicks).GetTotalSeconds());
	bGroupDriftValid = false;
	LeadIn.Cancel();
	if (Companion.IsValid())
	{
		Companion->NoteSeek();
	}

	// The frame that time is in, from just past its start, so the frame shown is
	// the one the readout (ParkedSeconds) names. Scrub, not Seek: a seek already
	// in flight is remembered as the next one rather than dropped, which is what
	// a drag or a held frame-step key needs.
	const int64 SeekTicks = FMath::Clamp<int64>(FTimespan::FromSeconds(FrameSeekSeconds(ParkedSeconds)).GetTicks(), 0, LastTicks);
	Player->Scrub(FTimespan(SeekTicks));
}

int64 SUnrealCanvasHolePunchMedia::FrameIndexAt(double Seconds) const
{
	if (KnownFps <= 0.0f)
	{
		return INDEX_NONE;
	}
	return FMath::Max<int64>(0, FMath::FloorToInt64(Seconds * KnownFps + UnrealCanvasPunchMediaDefs::FrameSlackFrames(KnownFps)));
}

double SUnrealCanvasHolePunchMedia::FrameSeekSeconds(double Seconds) const
{
	const int64 Index = FrameIndexAt(Seconds);
	return Index == INDEX_NONE ? Seconds : double(Index) / KnownFps + UnrealCanvasPunchMediaDefs::FramePastStartSeconds;
}

int64 SUnrealCanvasHolePunchMedia::ShownFrameIndex() const
{
	if (!Player.IsValid() || KnownFps <= 0.0f)
	{
		return INDEX_NONE;
	}
	const TRange<FMediaTimeStamp> Shown = Player->GetPlayerFacade()->GetLastProcessedVideoSampleTimeRange();
	if (Shown.IsEmpty() || !Shown.HasLowerBound())
	{
		return INDEX_NONE;
	}
	return FrameIndexAt(Shown.GetLowerBoundValue().Time.GetTotalSeconds());
}

double SUnrealCanvasHolePunchMedia::EndMarginSeconds() const
{
	const double Margin = FTimespan(UnrealCanvasPunchMediaDefs::EndMarginTicks).GetTotalSeconds();
	return KnownFps > 0.0f ? FMath::Min(Margin, 0.5 / KnownFps) : Margin;
}

void SUnrealCanvasHolePunchMedia::StartSeekProbe(double Target)
{
	if (bSeekVerdict || !Player.IsValid() || Target < 0.0)
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (SeekProbeStart > 0.0)
	{
		// Superseded before it landed, as in a drag. What it tells us is only
		// that it took at least this long, which matters once that is slow.
		const double Waited = Now - SeekProbeStart;
		SeekProbeStart = 0.0;
		if (Waited >= UnrealCanvasPunchMediaDefs::SlowSeekSeconds)
		{
			RecordSeekSample(Waited);
			if (bSeekVerdict)
			{
				return;
			}
		}
	}

	// A seek to where the player already is (a step clamped at the end) would
	// read as instant.
	const double FrameSeconds = KnownFps > 0.0f ? 1.0 / KnownFps : 1.0 / 24.0;
	if (FMath::Abs(Player->GetTime().GetTotalSeconds() - Target) <= FrameSeconds)
	{
		return;
	}

	SeekProbeStart = Now;
	SeekProbeTarget = Target;
}

void SUnrealCanvasHolePunchMedia::TickSeekProbe()
{
	if (SeekProbeStart <= 0.0 || !Player.IsValid())
	{
		return;
	}

	// A paused player's clock stays put until the seek lands, then jumps to the
	// frame it presents.
	const double Waited = FPlatformTime::Seconds() - SeekProbeStart;
	const double FrameSeconds = KnownFps > 0.0f ? 1.0 / KnownFps : 1.0 / 24.0;
	const bool bLanded = FMath::Abs(Player->GetTime().GetTotalSeconds() - SeekProbeTarget) <= FrameSeconds;
	if (bLanded || Waited >= UnrealCanvasPunchMediaDefs::SeekProbeTimeoutSeconds)
	{
		SeekProbeStart = 0.0;
		RecordSeekSample(Waited);
	}
}

void SUnrealCanvasHolePunchMedia::RecordSeekSample(double Seconds)
{
	SeekSamples.Add(Seconds);
	const double Median = MedianSeekSeconds();
	UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media seek took %.0f ms (median %.0f ms over %d): %ls",
		Seconds * 1000.0, Median * 1000.0, SeekSamples.Num(), *FPaths::GetCleanFilename(OpenFile));

	const double Slow = UnrealCanvasPunchMediaDefs::SlowSeekSeconds;
	if (Seconds >= 2.0 * Slow || (SeekSamples.Num() >= 2 && Median >= Slow))
	{
		bSeekVerdict = true;
		UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media: seeking %ls is slow, making a TMV", *FPaths::GetCleanFilename(OpenFile));
		FUnrealCanvasPunchTmvCache::Request(OpenFile, SourcePlayerName);
	}
	else if (SeekSamples.Num() >= UnrealCanvasPunchMediaDefs::FastSeekSamples && Median < Slow)
	{
		bSeekVerdict = true;
		UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media: seeking %ls is fast enough, no TMV", *FPaths::GetCleanFilename(OpenFile));
	}
}

double SUnrealCanvasHolePunchMedia::MedianSeekSeconds() const
{
	if (SeekSamples.IsEmpty())
	{
		return 0.0;
	}
	TArray<double> Sorted = SeekSamples;
	Sorted.Sort();
	const int32 Mid = Sorted.Num() / 2;
	return (Sorted.Num() % 2) ? Sorted[Mid] : 0.5 * (Sorted[Mid - 1] + Sorted[Mid]);
}

FString SUnrealCanvasHolePunchMedia::HandleControl(const FString& CommandJson)
{
	TSharedPtr<FJsonObject> Command;
	if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(CommandJson), Command) && Command.IsValid())
	{
		const FString Op = Command->GetStringField(TEXT("op"));
		if (Op == TEXT("carry"))
		{
			FPendingCarry Carry;
			const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
			if (Command->TryGetArrayField(TEXT("files"), Files))
			{
				for (const TSharedPtr<FJsonValue>& F : *Files)
				{
					Carry.Files.Add(F->AsString());
				}
			}
			// Clamped as a seek is: CarrySeconds reads negative as "no carry running".
			Command->TryGetNumberField(TEXT("time"), Carry.Seconds);
			Carry.Seconds = FMath::Max(0.0, Carry.Seconds);
			Command->TryGetBoolField(TEXT("playing"), Carry.bPlaying);
			Carry.At = FPlatformTime::Seconds();
			PendingCarry = MoveTemp(Carry);
		}
		else if (IsGrouped() && (Op == TEXT("play") || Op == TEXT("pause") || Op == TEXT("seek")))
		{
			// The group decides when a grouped clip plays and where it is
			// (UUnrealCanvasHolePunchBinding::MediaControl's group ops). A command for
			// one of its surfaces would only be undone on the next tick.
		}
		else if (Op == TEXT("play"))
		{
			if (CarrySeconds >= 0.0)
			{
				bCarryPlaying = true;
			}
			SetPlaying(true);
		}
		else if (Op == TEXT("pause"))
		{
			if (CarrySeconds >= 0.0)
			{
				bCarryPlaying = false;
			}
			SetPlaying(false);
		}
		else if (Op == TEXT("sound"))
		{
			// The web's speaker toggle. The setting is UE's (UnrealCanvasPunchSound), shared with the canvas.
			bool bMuted = true;
			if (Command->TryGetBoolField(TEXT("muted"), bMuted))
			{
				// Asking for sound gives a player that failed on this file another go.
				if (!bMuted)
				{
					bRetrySoundOnPlay = false;
				}
				if (bMuted != UnrealCanvasPunchSound::IsMuted())
				{
					UnrealCanvasPunchSound::SetMuted(bMuted);
					UE_LOGF(LogUnrealCanvasPunchMedia, Log, "punch media sound %ls", bMuted ? TEXT("muted") : TEXT("on"));
				}
			}
		}
		else if (Op == TEXT("tmv"))
		{
			// The user wants a TMV whatever the measured seeks say. While the file
			// is still opening the request waits for it, rather than being lost.
			if (bReported && !bSwapping && !bPlayingTmv)
			{
				RequestTmv();
			}
			else if (!bReported)
			{
				bTmvRequested = true;
			}
		}
		else if (Op == TEXT("seek"))
		{
			// Clamped here, not only in SeekTo: RestoreSeconds and CarrySeconds
			// read negative as "nothing pending".
			const double Seconds = FMath::Max(0.0, Command->GetNumberField(TEXT("time")));
			if (CarrySeconds >= 0.0)
			{
				// A seek mid-carry retargets it: the swap waits for this frame.
				CarrySeconds = Seconds;
				bCarryPlaying = false;
				CarryTicksSinceLanded = -1;
			}
			if (bSwapping)
			{
				// Lands once the swapped-to file is open.
				RestoreSeconds = Seconds;
				bRestorePlaying = false;
				ParkedSeconds = Seconds;
			}
			else
			{
				SetPlaying(false);
				SeekTo(Seconds);
				if (CarrySeconds >= 0.0 && bCarrySeekIssued)
				{
					if (ParkedSeconds >= 0.0)
					{
						CarrySeconds = ParkedSeconds;
					}
					CarrySeekIssuedAt = FPlatformTime::Seconds();
				}
			}

			// The user is scrubbing or stepping: time it, and if this file seeks
			// slowly, start the TMV that makes it cheap.
			bool bScrub = false;
			// ParkedSeconds is -1 when SeekTo had no duration to clamp against and
			// did not seek: nothing to time then.
			if (Command->TryGetBoolField(TEXT("scrub"), bScrub) && bScrub && bReported && !bSwapping && !bPlayingTmv
				&& ParkedSeconds >= 0.0)
			{
				StartSeekProbe(ParkedSeconds);
			}
		}
	}
	return StateJson();
}

FString SUnrealCanvasHolePunchMedia::StateJson() const
{
	const TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	State->SetStringField(TEXT("file"), OpenFile);
	// Mid-carry the new file is not ready yet: it is still on its way to the
	// carried time, and the web would otherwise seek it there a second time.
	State->SetBoolField(TEXT("ready"), bReported && !bFailed && Player.IsValid() && CarrySeconds < 0.0);
	State->SetBoolField(TEXT("failed"), bFailed);
	if (Player.IsValid())
	{
		// While parked, the time asked for rather than the decoder's, which lags
		// a scrub by a few frames and would make the readout step backwards.
		// Mid-swap the player is reopening: report where it will land.
		const bool bParked = !PlayingIntent();
		// Paused without a seek, the frame on screen.
		const double Time = CarrySeconds >= 0.0
			? CarrySeconds
			: (bSwapping && RestoreSeconds >= 0.0)
			? RestoreSeconds
			: bParked ? (ParkedSeconds >= 0.0 ? ParkedSeconds : PausedClockSeconds()) : Player->GetTime().GetTotalSeconds();
		State->SetBoolField(TEXT("playing"), !bParked);
		State->SetNumberField(TEXT("time"), Time);
		State->SetNumberField(TEXT("duration"), KnownDuration);
		State->SetNumberField(TEXT("fps"), KnownFps);
		// How smoothly it plays, over the last second: pictures shown, the longest wait for one, frames jumped over.
		if (FrameMeter.IsMeasuring())
		{
			State->SetNumberField(TEXT("shownFps"), FMath::RoundToFloat(FrameMeter.GetShownFps() * 10.f) / 10.f);
			State->SetNumberField(TEXT("worstGapMs"), FrameMeter.GetWorstGapMs());
			State->SetNumberField(TEXT("skipped"), FrameMeter.GetSkippedFrames());
		}
		// Only where the toggle does something: a clip with its own sound, in an editor with sound.
		State->SetBoolField(TEXT("hasSound"), HasOwnSound()
			&& (SourceHasSound.Get(false) || Player->GetNumTracks(EMediaPlayerTrack::Audio) > 0));
		State->SetBoolField(TEXT("muted"), UnrealCanvasPunchSound::IsMuted());
	}

	float Progress = 0.0f;
	const FUnrealCanvasPunchTmvCache::EState Tmv = FUnrealCanvasPunchTmvCache::GetState(OpenFile, &Progress);
	const TCHAR* TmvState =
		bPlayingTmv ? TEXT("playing")
		: Tmv == FUnrealCanvasPunchTmvCache::EState::Encoding ? TEXT("encoding")
		: bTmvBroken || Tmv == FUnrealCanvasPunchTmvCache::EState::Failed ? TEXT("failed")
		: Tmv == FUnrealCanvasPunchTmvCache::EState::Ready ? TEXT("ready")
		: TEXT("none");
	State->SetStringField(TEXT("tmv"), TmvState);
	if (SeekSamples.Num() > 0)
	{
		State->SetNumberField(TEXT("seekMs"), FMath::RoundToInt(MedianSeekSeconds() * 1000.0));
	}
	if (Tmv == FUnrealCanvasPunchTmvCache::EState::Encoding)
	{
		State->SetNumberField(TEXT("tmvProgress"), Progress);
	}

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(State, Writer);
	return Out;
}

void SUnrealCanvasHolePunchMedia::TickRange()
{
	// Slot 1 follows slot 0's time instead, and a grouped clip its group's.
	if (RangeStart < 0.0 || !Player.IsValid() || Slot == 1 || IsGrouped())
	{
		AppliedRangeStart = -1.0;
		if (Player.IsValid() && !AppliedWindow.IsEmpty())
		{
			Player->SetPlaybackTimeRange(TRange<FTimespan>::Empty());
		}
		AppliedWindow = TRange<FTimespan>::Empty();
		return;
	}
	// A seek in flight: the clock still shows the frame before it, which would
	// read as outside the window and queue the same seek again.
	if (Player->GetPlayerFacade()->IsSeeking())
	{
		return;
	}
	const bool bOpened = AppliedRangeStart == UnrealCanvasPunchMediaDefs::OpenedRangeStart;
	const bool bNewStart = !bOpened && RangeStart != AppliedRangeStart;
	AppliedRangeStart = RangeStart;

	const double FrameSeconds = KnownFps > 0.0f ? 1.0 / KnownFps : 1.0 / 24.0;
	const double LastFrame = KnownDuration > 0.0
		? KnownDuration - FTimespan(UnrealCanvasPunchMediaDefs::EndMarginTicks).GetTotalSeconds()
		: TNumericLimits<double>::Max();
	const double Start = FMath::Min(RangeStart, LastFrame);
	// Back to the start before the player's own wrap at the clip's end, which
	// would show the clip's first frames on the way.
	const double End = FMath::Min(RangeEnd > RangeStart ? RangeEnd : LastFrame, LastFrame - FrameSeconds);
	const double Time = Player->GetTime().GetTotalSeconds();

	if (Start >= End)
	{
		// The window starts at the clip's last frame or past it: that frame, still.
		if (Player->IsPlaying())
		{
			Player->Pause();
		}
		bRangeHeld = true;
		if (FMath::Abs(Time - Start) > FrameSeconds)
		{
			SeekTo(Start);
		}
		return;
	}
	if (bRangeHeld)
	{
		bRangeHeld = false;
		if (bWantsPlaying)
		{
			SetPlaying(true);
		}
	}
	// A player that plays a range loops the window itself, with no seek at
	// each wrap: a long-GOP seek holds the picture for up to half a second.
	if (Player->SupportsPlaybackTimeRange() && KnownDuration > 0.0)
	{
		const double WindowEnd = RangeEnd > RangeStart ? FMath::Min(RangeEnd, KnownDuration) : KnownDuration;
		const TRange<FTimespan> Window(FTimespan::FromSeconds(Start), FTimespan::FromSeconds(WindowEnd));
		if (Window != AppliedWindow && Player->SetPlaybackTimeRange(Window))
		{
			AppliedWindow = Window;
		}
		if (Window == AppliedWindow)
		{
			if (bNewStart || (bOpened && (Time < Start - 0.05 || Time >= WindowEnd)))
			{
				SeekTo(Start);
			}
			return;
		}
	}
	// A new in-point jumps there, as the page's preview does. Otherwise a clip
	// just opened, or playing, that is outside the window goes to its start.
	if (bNewStart || ((bOpened || bWantsPlaying) && (Time < Start - 0.05 || Time >= End)))
	{
		SeekTo(Start);
		if (bWantsPlaying)
		{
			ParkedSeconds = -1.0;
		}
	}
}

bool SUnrealCanvasHolePunchMedia::HasOwnSound() const
{
	// A grouped clip is silent: several takes at once would play over each other. A timeline's
	// clip is heard at the volume the page gives it.
	return Slot != 1 && !bSurfaceAutoplay && (!IsGrouped() || VolumeKeys.IsSet()) && GEngine != nullptr && GEngine->UseSound();
}

bool SUnrealCanvasHolePunchMedia::IsAudible() const
{
	return HasOwnSound() && !UnrealCanvasPunchSound::IsMuted() && (!IsGrouped() || bInWindow);
}

float SUnrealCanvasHolePunchMedia::SoundVolume() const
{
	return IsGrouped() ? GroupVolume : 1.0f;
}

bool SUnrealCanvasHolePunchMedia::GetSlotRect(const UUnrealCanvasHolePunchBinding& B, FUnrealCanvasHolePunchRect& Out) const
{
	if (Slot < 2)
	{
		Out = B.GetLatest();
		return true;
	}
	return B.GetSurfaceInSlot(Slot, Out) && FPlatformTime::Seconds() - Out.ReceivedAt <= UnrealCanvasPunchMediaDefs::StaleSurfaceSeconds;
}

void SUnrealCanvasHolePunchMedia::ReportSlotState(bool bReady)
{
	bSlotReady = bReady;
	UUnrealCanvasHolePunchBinding* B = Binding.Get();
	if (B && Slot >= 2)
	{
		B->SetSlotContentState(Slot, ClientId, OpenSignature, bReady);
	}
}

void SUnrealCanvasHolePunchMedia::ReportSlotFailed()
{
	bSlotReady = false;
	UUnrealCanvasHolePunchBinding* B = Binding.Get();
	if (B && Slot >= 2)
	{
		B->SetSlotContentFailed(Slot, ClientId, OpenSignature);
	}
}

TOptional<FSlateRenderTransform> SUnrealCanvasHolePunchMedia::GetZoomTransform() const
{
	if (FMath::IsNearlyEqual(ZoomScale, 1.0f) && ZoomOffset.IsNearlyZero())
	{
		return TOptional<FSlateRenderTransform>();
	}
	// The offset is CSS pixels of the surface; this widget spans the same surface in its own units.
	// Before it has been laid out there is no telling how big a CSS pixel is, so nothing is drawn moved.
	const double LocalWidth = GetTickSpaceGeometry().GetLocalSize().X;
	if (ZoomRectWidth <= 0.0 || LocalWidth <= 0.0)
	{
		return TOptional<FSlateRenderTransform>();
	}
	return FSlateRenderTransform(FScale2D(ZoomScale), FVector2D(ZoomOffset * (LocalWidth / ZoomRectWidth)));
}

bool SUnrealCanvasHolePunchMedia::SoundLeads() const
{
	// A grouped clip's sound follows its picture (FUnrealCanvasPunchSoundCompanion::Follow).
	return Companion.IsValid() && !IsGrouped() && Companion->Leads() && IsAudible();
}

bool SUnrealCanvasHolePunchMedia::IsHeldForSound() const
{
	return SoundLeads() && Companion->IsHoldingPicture();
}

void SUnrealCanvasHolePunchMedia::DetachSound()
{
	Companion.Reset();
	if (Sound.IsValid())
	{
		Sound->Detach();
	}
}

bool SUnrealCanvasHolePunchMedia::PlayingIntent() const
{
	return CarrySeconds >= 0.0 ? bCarryPlaying : bSwapping ? bRestorePlaying : bWantsPlaying;
}

void SUnrealCanvasHolePunchMedia::CaptureFrame(TFunction<void(const FString&)> Done) const
{
	// Ready-gated for the same reason the 3D tier's capture is: the probe caches
	// this under the CURRENT signature, and before ready there is nothing, or the
	// previous clip, behind it. The exception is a held picture (a carried switch
	// or a hand-over): it is what the screen shows for this signature, and the
	// capture takes whatever texture the brush draws.
	UMediaTexture* Shown = Cast<UMediaTexture>(Brush.GetResourceObject());
	const bool bShowing = (bReported && bHasPicture) || (HeldTexture.IsValid() && Shown == HeldTexture.Get());
	FTextureResource* Resource = bShowing && Shown ? Shown->GetResource() : nullptr;
	if (!Resource)
	{
		Done(FString());
		return;
	}

	// Off the game thread (FUnrealCanvasPunchFrameCapture). The texture outlives the render commands this queues: its
	// resource is released through the render thread.
	FrameCapture.Request([Resource]() -> FRHITexture* { return Resource->TextureRHI.GetReference(); }, MoveTemp(Done), ShownRotationCCW());
}

const FSlateBrush* SUnrealCanvasHolePunchMedia::GetPlanPictureBrush() const
{
	if (!Plan.IsSet() || !Plan->bUnderlay)
	{
		return &Brush;
	}
	// The foreground belongs to the primary: slot 1 and the still are its.
	if (Slot != 0)
	{
		return nullptr;
	}
	if (StillTexture.IsValid())
	{
		return &StillBrush;
	}
	const TSharedPtr<SUnrealCanvasHolePunchMedia> Foreground = GetLive(1);
	if (!Foreground.IsValid() || (Plan->bHideAtEnd && Foreground->bHeldAtEnd))
	{
		return nullptr;
	}
	return Foreground->GetPictureBrush();
}

int32 SUnrealCanvasHolePunchMedia::ShownRotationCCW() const
{
	return HeldTexture.IsValid() && Brush.GetResourceObject() == HeldTexture.Get() ? HeldRotationCCW : RotationCCW;
}

int32 SUnrealCanvasHolePunchMedia::GetPlanPictureRotation() const
{
	if (!Plan.IsSet() || !Plan->bUnderlay)
	{
		return ShownRotationCCW();
	}
	// A still's image is upright; a foreground clip turns as its own file says.
	const TSharedPtr<SUnrealCanvasHolePunchMedia> Foreground = Slot == 0 && !StillTexture.IsValid() ? GetLive(1) : nullptr;
	return Foreground.IsValid() ? Foreground->ShownRotationCCW() : 0;
}

const FSlateBrush* SUnrealCanvasHolePunchMedia::GetPictureBrush() const
{
	return GetImageVisibility() != EVisibility::Collapsed ? &Brush : nullptr;
}

void SUnrealCanvasHolePunchMedia::ReconcileStill(const FUnrealCanvasHolePunchRect& R)
{
	const bool bWanted = Slot == 0 && Plan.IsSet() && Plan->bUnderlay && UUnrealCanvasHolePunchBinding::IsStillFile(R.File2);
	const FString Signature = bWanted ? R.File2 + TEXT("|") + R.Hash2 : FString();
	if (!Signature.Equals(StillSignature, ESearchCase::CaseSensitive))
	{
		StillSignature = Signature;
		ReleaseStill();
		if (bWanted)
		{
			// Off the game thread: a large PNG or EXR takes a few hundred milliseconds.
			StillLoad = Async(EAsyncExecution::ThreadPool, [File = R.File2]() -> TSharedPtr<FImage>
			{
				TSharedPtr<FImage> Image = MakeShared<FImage>();
				if (!FImageUtils::LoadImage(*File, *Image))
				{
					return nullptr;
				}
				const int32 LongEdge = FMath::Max(Image->SizeX, Image->SizeY);
				if (LongEdge > UnrealCanvasPunchMediaDefs::MaxStillSize)
				{
					const double Scale = double(UnrealCanvasPunchMediaDefs::MaxStillSize) / LongEdge;
					FImage Smaller;
					Image->ResizeTo(Smaller, FMath::Max(1, FMath::RoundToInt(Image->SizeX * Scale)),
						FMath::Max(1, FMath::RoundToInt(Image->SizeY * Scale)), ERawImageFormat::BGRA8, EGammaSpace::sRGB);
					*Image = MoveTemp(Smaller);
				}
				else
				{
					Image->ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
				}
				return Image;
			});
		}
		return;
	}

	if (StillLoad.IsValid() && StillLoad.IsReady())
	{
		// The engine has logged why a file would not load.
		const TSharedPtr<FImage> Image = StillLoad.Get();
		StillLoad.Reset();
		if (UTexture2D* Loaded = Image.IsValid() ? FImageUtils::CreateTexture2DFromImage(*Image) : nullptr)
		{
			StillTexture.Reset(Loaded);
			StillBrush.DrawAs = ESlateBrushDrawType::Image;
			StillBrush.SetResourceObject(Loaded);
			StillBrush.ImageSize = FVector2f(static_cast<float>(Loaded->GetSizeX()), static_cast<float>(Loaded->GetSizeY()));
		}
	}
}

void SUnrealCanvasHolePunchMedia::ReleaseStill()
{
	StillLoad.Reset();
	StillBrush.SetResourceObject(nullptr);
	StillTexture.Reset();
}

EVisibility SUnrealCanvasHolePunchMedia::GetImageVisibility() const
{
	return (bInWindow && (bHasPicture || HeldTexture.IsValid()) && Brush.GetResourceObject() != nullptr)
		? EVisibility::HitTestInvisible
		: EVisibility::Collapsed;
}

void SUnrealCanvasHolePunchMedia::ReconcileMipSelect()
{
	const bool bOn = UnrealCanvasPunchMipSelect::IsEnabled();
	// Only ImgMedia reads the registration, and of what the punch opens it plays the TMVs: a clip's own, or a TMV
	// file put on the surface as it is.
	if (bOn && FUnrealCanvasPunchTmvCache::IsTmv(PlayFile) && Texture.IsValid())
	{
		MipRegistration.Register(Texture.Get(), MipProvider.ToSharedRef());
	}
	else
	{
		MipRegistration.Reset();
	}
	if (!bOn || !HeldTexture.IsValid())
	{
		HeldMipRegistration.Reset();
	}
	if (!MipRegistration.IsActive() && !HeldMipRegistration.IsActive())
	{
		return;
	}

	FUnrealCanvasPunchTileVisibilityProvider::FInputs Inputs = MipProvider->GetInputs();
	const FIntPoint ImageSize(FMath::RoundToInt32(Brush.ImageSize.X), FMath::RoundToInt32(Brush.ImageSize.Y));
	const FVector2D Measured = MeasureDrawnSize();
	if (UnrealCanvasPunchMipSelect::ShouldReport(ImageSize, Inputs.DrawnSizePx, Measured))
	{
		Inputs.DrawnSizePx = Measured;
	}
	// A Transform or Merge preview places the picture (or slot 1's, its foreground) at a scale of its own.
	Inputs.bFullResolution = Plan.IsSet();
	MipProvider->SetInputs(Inputs);
}

FVector2D SUnrealCanvasHolePunchMedia::MeasureDrawnSize() const
{
	// Brush.ImageSize is the drawn texture's size only once the brush draws one.
	if (Brush.GetResourceObject() == nullptr)
	{
		return FVector2D::ZeroVector;
	}
	// The last paint's geometry: a tier that is not drawn keeps the size it was last drawn at. Local units to screen
	// pixels covers the display's scale and any transform above this widget, the larger axis should they differ.
	const FGeometry& Geometry = GetPaintSpaceGeometry();
	const FSlateRenderTransform& ToScreen = Geometry.GetAccumulatedRenderTransform();
	const double PixelsPerUnit = FMath::Max(ToScreen.TransformVector(FVector2D(1.0, 0.0)).Size(), ToScreen.TransformVector(FVector2D(0.0, 1.0)).Size());
	// The scale box and the turned picture fit the image to this widget, and the page's zoom scales it from there.
	const double Zoom = GetZoomTransform().IsSet() ? ZoomScale : 1.0;
	return UnrealCanvasPunchMipSelect::DrawnSize(FVector2D(Brush.ImageSize),FVector2D(Geometry.GetLocalSize()), ShownRotationCCW() % 180 != 0, Zoom, PixelsPerUnit);
}

FString SUnrealCanvasHolePunchMedia::DescribeMipSelect() const
{
	if (MipRegistration.IsActive() || HeldMipRegistration.IsActive())
	{
		return MipProvider->Describe();
	}
	return FUnrealCanvasPunchTmvCache::IsTmv(PlayFile) ? TEXT("every level (UnrealCanvas.HolePunch.TmvMipSelect 0)") : TEXT("n/a");
}
