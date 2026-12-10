// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/SUnrealCanvasHolePunchSurfaces.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "HAL/PlatformTime.h"
#include "HolePunch/UnrealCanvasHolePunchViewport.h"
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "HolePunch/UnrealCanvasPunchMediaKinds.h"
#include "HolePunch/SUnrealCanvasHolePunchMedia.h"
#include "HolePunch/SUnrealCanvasPunchCutout.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

void SUnrealCanvasHolePunchSurfaces::Construct(const FArguments& InArgs)
{
	Binding = InArgs._Binding;
	KeyForwardTarget = InArgs._KeyForwardTarget;
	RectToOffset = InArgs._RectToOffset;
	ChildSlot
	[
		SAssignNew(Canvas, SConstraintCanvas)
	];

	// The surfaces' tiers exist from the start, not from the first tick: a
	// rebuilt panel (F11) builds this while the old one still runs, so each new
	// media tier takes its clip over from the old one where it is.
	SyncSurfaces(FPlatformTime::Seconds());
}

void SUnrealCanvasHolePunchSurfaces::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SyncSurfaces(FPlatformTime::Seconds());
}

void SUnrealCanvasHolePunchSurfaces::SyncSurfaces(double Now)
{
	const UUnrealCanvasHolePunchBinding* B = Binding.Get();
	const TArray<FUnrealCanvasHolePunchRect> Surfaces = B ? B->GetSurfaces() : TArray<FUnrealCanvasHolePunchRect>();

	// Surfaces that overlap (a timeline's clips over one rect) stack in list
	// order, the first at the bottom, whatever the project's canvas z-order
	// setting (USlateSettings::bExplicitCanvasChildZOrder). One that moves in
	// the list keeps its widgets and only changes place in the stack.
	TSet<int32> Named;
	for (int32 Index = 0; Index < Surfaces.Num(); ++Index)
	{
		const int32 Slot = Surfaces[Index].SurfaceSlot;
		const float ZOrder = static_cast<float>(Index);
		Named.Add(Slot);
		if (FSurfaceWidget* Existing = SurfaceWidgets.Find(Slot))
		{
			Existing->GoneSince = 0.0;
			if (Existing->CanvasSlot->GetZOrder() != ZOrder)
			{
				Existing->CanvasSlot->SetZOrder(ZOrder);
			}
		}
		else
		{
			AddSurfaceWidget(Slot, ZOrder);
		}
	}

	// A slot the rect stops naming keeps its widgets for a moment: a payload can
	// drop a surface for a frame or two (a React remount), and a rebuilt viewport
	// starts over, without its content or camera. Meanwhile they are collapsed,
	// as for any surface the rect does not name.
	for (auto It = SurfaceWidgets.CreateIterator(); It; ++It)
	{
		FSurfaceWidget& Entry = It.Value();
		if (Named.Contains(It.Key()))
		{
			continue;
		}
		if (Entry.GoneSince == 0.0)
		{
			Entry.GoneSince = Now;
		}
		else if (Now - Entry.GoneSince >= UUnrealCanvasHolePunchBinding::SurfaceGraceSeconds)
		{
			Canvas->RemoveSlot(Entry.Widget.ToSharedRef());
			It.RemoveCurrent();
		}
	}
}

void SUnrealCanvasHolePunchSurfaces::AddSurfaceWidget(int32 Slot, float ZOrder)
{
	const TWeakObjectPtr<UUnrealCanvasHolePunchBinding> WeakBinding = Binding;
	const FRectToOffset ToOffset = RectToOffset;
	auto Surface = [WeakBinding, Slot](FUnrealCanvasHolePunchRect& Out)
	{
		const UUnrealCanvasHolePunchBinding* B = WeakBinding.Get();
		return B && B->GetSurfaceInSlot(Slot, Out);
	};
	auto IsReady = [WeakBinding, Slot]()
	{
		const UUnrealCanvasHolePunchBinding* B = WeakBinding.Get();
		return B && B->IsSurfaceInSlotReady(Slot);
	};
	auto IsFailed = [WeakBinding, Slot]()
	{
		const UUnrealCanvasHolePunchBinding* B = WeakBinding.Get();
		return B && B->IsSurfaceInSlotFailed(Slot);
	};
	// Which tier draws the surface, as the panel decides for the primary.
	auto IsMedia = [Surface]()
	{
		FUnrealCanvasHolePunchRect R;
		return Surface(R) && FUnrealCanvasPunchMediaKinds::Contains(R.View);
	};

	FSurfaceWidget Added;
	Added.Widget =
		SNew(SUnrealCanvasPunchCutout)
		.Covers_Lambda([WeakBinding, Slot]() -> TArray<FBox2f>
		{
			const UUnrealCanvasHolePunchBinding* B = WeakBinding.Get();
			return B ? B->GetDelayedCovers(Slot, UUnrealCanvasHolePunchBinding::GetConfiguredDelay()) : TArray<FBox2f>();
		})
		.Visibility_Lambda([Surface, IsReady, IsFailed]() -> EVisibility
		{
			// Same freshness rule as the panel's own punch: a probe that
			// stopped sending (page reload) must not leave a frozen viewport.
			// Content its tier gave up on is left to the page, which draws its
			// own picture there, as for a failed primary. Only the media tier
			// reports that, and it ticks while collapsed, so a live picture
			// still comes back on its sender's first frame. No surface under
			// this one shows through instead: its box is in the covers of the
			// surfaces it lies over (GetDelayedCovers), which leave it out.
			FUnrealCanvasHolePunchRect R;
			const bool bFresh = Surface(R)
				&& ((FPlatformTime::Seconds() - R.ReceivedAt) < 1.0 || (GFrameCounter - R.ReceivedFrame) <= 5);
			if (!bFresh || !R.bVisible || R.Size.X <= 1.0f || IsFailed())
			{
				return EVisibility::Collapsed;
			}
			// Content not ready (loading, or a 3D load that failed): curtained,
			// and the mouse goes to the page beneath. It stays painted rather
			// than collapsed, because its client loads content as it ticks,
			// and only a painted viewport ticks. A video takes no input at
			// all: the page under it handles the click, as for the primary.
			return IsReady() && !FUnrealCanvasPunchMediaKinds::Contains(R.View)
				? EVisibility::Visible
				: EVisibility::HitTestInvisible;
		})
		[
			SNew(SOverlay)
			// Visibility on wrapper boxes: SEditorViewport does not forward it.
			+ SOverlay::Slot()
			[
				SNew(SBox)
				.Visibility_Lambda([IsMedia]() { return IsMedia() ? EVisibility::Collapsed : EVisibility::Visible; })
				[
					SNew(SUnrealCanvasHolePunchViewport)
					.Binding(WeakBinding)
					.Slot(Slot)
					.KeyForwardTarget(KeyForwardTarget.Pin())
				]
			]
			// Ticks on its own, so it opens its clip while still collapsed.
			+ SOverlay::Slot()
			[
				SNew(SBox)
				.Visibility_Lambda([IsMedia]() { return IsMedia() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				[
					SNew(SUnrealCanvasHolePunchMedia)
					.Binding(WeakBinding)
					.Slot(Slot)
				]
			]
			// The punch's background over content that is not ready, as the
			// primary's curtain covers its own wait. Not over a timeline's clip:
			// one opening ahead of its window would cover the clips under it, and
			// it draws nothing until its picture is there.
			+ SOverlay::Slot()
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(UUnrealCanvasHolePunchBinding::PunchBackgroundColor())
				.Visibility_Lambda([Surface, IsReady]()
				{
					FUnrealCanvasHolePunchRect R;
					const bool bTimelineClip = Surface(R) && R.bHasWindow && !R.Group.IsEmpty();
					return IsReady() || bTimelineClip ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
				})
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Bottom)
			.Padding(6.0f)
			[
				MakeCaption(TAttribute<FString>::CreateLambda([Surface]() -> FString
				{
					FUnrealCanvasHolePunchRect R;
					return Surface(R) ? R.Label : FString();
				}))
			]
		];

	Canvas->AddSlot()
		.Expose(Added.CanvasSlot)
		.ZOrder(ZOrder)
		.Anchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f))
		.Alignment(FVector2D::ZeroVector)
		.AutoSize(false)
		// Delayed as the primary's rect is, so all surfaces stay with the page.
		.Offset(TAttribute<FMargin>::CreateLambda([WeakBinding, Slot, ToOffset]() -> FMargin
		{
			const UUnrealCanvasHolePunchBinding* B = WeakBinding.Get();
			FUnrealCanvasHolePunchRect R;
			return B && B->GetDelayedSurfaceInSlot(Slot, UUnrealCanvasHolePunchBinding::GetConfiguredDelay(), R) && ToOffset.IsBound()
				? ToOffset.Execute(R) : FMargin(0.0f);
		}))
		[
			Added.Widget.ToSharedRef()
		];
	SurfaceWidgets.Add(Slot, MoveTemp(Added));
}

TSharedRef<SWidget> SUnrealCanvasHolePunchSurfaces::MakeCaption(TAttribute<FString> Text)
{
	// The page's tile caption: white on translucent black, 11 px, rounded.
	static const FSlateRoundedBoxBrush Background(FLinearColor(0.0f, 0.0f, 0.0f, 0.55f), 4.0f);
	return SNew(SBorder)
		.BorderImage(&Background)
		.Padding(FMargin(8.0f, 2.0f))
		.Visibility_Lambda([Text]() -> EVisibility
		{
			return Text.Get().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
		})
		[
			SNew(STextBlock)
			.Text_Lambda([Text]() { return FText::FromString(Text.Get()); })
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			.ColorAndOpacity(FLinearColor::White)
		];
}
