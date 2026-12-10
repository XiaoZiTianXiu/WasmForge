// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUITreeVisualizer.h"
#include "CommonActivatableWidget.h"
#include "CommonInputSubsystem.h"
#include "CommonUIQuery.h"
#include "Components/Widget.h"
#include "Containers/ArrayView.h"
#include "Editor/EditorEngineDelegates.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Layout/Geometry.h"
#include "Layout/SlateRect.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SPopup.h"
#include "Widgets/SLeafWidget.h"

namespace CommonUITreeVisualizerPrivate
{
	// Matches the event logger's subscription sweep: fast enough that a mislabeled state is never
	// visible for long, slow enough to iterate every activatable widget without cost.
	static constexpr float RefreshSeconds = 0.25f;

	// Drawn above HUD and menu content so the debug outlines are never occluded by the UI
	// being debugged.
	static constexpr int32 OverlayZOrder = 10000;

	// Debug text competes with whatever UI is being debugged, so it is sized to stay legible in a
	// downscaled screenshot rather than to be unobtrusive.
	static constexpr int32 LabelFontSize = 12;
	static constexpr int32 LegendFontSize = 13;
	static constexpr float LegendLineHeight = 18.0f;

	/** Keeps labels off the outline they describe, and off each other once stacked. */
	static constexpr float LabelGap = 2.0f;

	/** Labels are drawn on an opaque plate; without it, text over busy UI is unreadable. */
	static constexpr float LabelPaddingX = 3.0f;
	static constexpr float LabelPaddingY = 1.0f;
	static const FLinearColor LabelBackgroundColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.75f);

	/**
	 * Label text for activatables that opt out of activation focus. Deliberately unlike every outline
	 * color, so it reads as a property of the widget rather than as yet another state.
	 */
	static const FLinearColor NoActivationFocusLabelColor = FLinearColor(1.0f, 0.4f, 1.0f);

	/**
	 * The leafmost outline is drawn over a dark band on both sides. Its green alone vanishes against
	 * green UI, and against the thin green of the other activated outlines it surrounds.
	 */
	static constexpr float LeafmostHaloThickness = 3.0f;
	static const FLinearColor HaloColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.9f);

	/** Short enough that a dashed outline still reads as a rectangle around a small widget. */
	static constexpr float DashLengthPx = 6.0f;

	static constexpr float LegendMargin = 8.0f;

	static FLinearColor GetStateColor(ECommonUIOverlayState State)
	{
		switch (State)
		{
		case ECommonUIOverlayState::Leafmost:                   return FLinearColor(0.0f, 1.0f, 0.0f);
		case ECommonUIOverlayState::ActiveRootBoundary:          return FLinearColor::White;
		case ECommonUIOverlayState::Activated:                   return FLinearColor(0.0f, 0.6f, 0.0f);
		case ECommonUIOverlayState::ActivatedOutsideActiveRoot:  return FLinearColor(1.0f, 1.0f, 0.0f);
		case ECommonUIOverlayState::Deactivated:                 return FLinearColor(0.35f, 0.35f, 0.35f);
		case ECommonUIOverlayState::DesiredFocusTarget:          return FLinearColor(0.0f, 1.0f, 1.0f);
		case ECommonUIOverlayState::SlateFocus:                  return FLinearColor(1.0f, 0.5f, 0.0f);
		default:                                                 return FLinearColor::White;
		}
	}

	/**
	 * Thicker outlines for the states the debugger is usually looking for. The leafmost is the one
	 * answer the overlay exists to give, so it is thickest by a clear margin.
	 */
	static float GetStateThickness(ECommonUIOverlayState State)
	{
		switch (State)
		{
		case ECommonUIOverlayState::Leafmost:
			return 10.0f;
		case ECommonUIOverlayState::DesiredFocusTarget:
		case ECommonUIOverlayState::SlateFocus:
			return 3.0f;
		case ECommonUIOverlayState::Activated:
		case ECommonUIOverlayState::ActivatedOutsideActiveRoot:
		case ECommonUIOverlayState::ActiveRootBoundary:
			return 2.0f;
		default:
			return 1.0f;
		}
	}

	/** Activated nodes other than the leafmost are dashed, so the one solid green ring is the leafmost. */
	static bool IsDashedOutline(ECommonUIOverlayState State)
	{
		switch (State)
		{
		case ECommonUIOverlayState::Activated:
		case ECommonUIOverlayState::ActivatedOutsideActiveRoot:
		case ECommonUIOverlayState::ActiveRootBoundary:
			return true;
		default:
			return false;
		}
	}

	static float GetStateHaloThickness(ECommonUIOverlayState State)
	{
		return State == ECommonUIOverlayState::Leafmost ? LeafmostHaloThickness : 0.0f;
	}

	static FLinearColor GetLabelColor(const FCommonUIOverlayEntry& Entry)
	{
		// Focus entries are not activatables, so the question does not apply to them.
		const bool bIsActivatable = Entry.State != ECommonUIOverlayState::DesiredFocusTarget
			&& Entry.State != ECommonUIOverlayState::SlateFocus;
		return bIsActivatable && !Entry.bSupportsActivationFocus
			? NoActivationFocusLabelColor
			: GetStateColor(Entry.State);
	}

	/** Deactivated outlines are context, not findings, so their labels never displace a real one. */
	static bool IsLowPriorityLabel(ECommonUIOverlayState State)
	{
		return State == ECommonUIOverlayState::Deactivated;
	}

	static void BuildLegend(const FCommonUIVisualizerConfig& Config, TArray<FString>& OutLines)
	{
		OutLines.Add(TEXT("CommonUI activation overlay"));
		OutLines.Add(TEXT("green bold + black halo = leafmost active node"));
		if (Config.bLeafmostOnly)
		{
			OutLines.Add(TEXT("(other activatables hidden: leafmost only)"));
		}
		else
		{
			OutLines.Add(TEXT("green dashed = activated in active root"));
			OutLines.Add(TEXT("yellow dashed = activated outside active root"));
			if (Config.bIncludeInactive)
			{
				OutLines.Add(TEXT("grey = deactivated"));
			}
			OutLines.Add(TEXT("white dashed = active root boundary"));
		}
		OutLines.Add(TEXT("cyan = desired focus target"));
		OutLines.Add(TEXT("orange = actual Slate focus"));
		if (Config.bShowLabels)
		{
			OutLines.Add(TEXT("magenta label = no activation focus"));
		}
	}

	/** Mirrors FActivatableTreeNode::GetLastPaintLayer, which is not reachable from outside the router. */
	static int32 ResolvePaintLayer(const UCommonActivatableWidget& Widget)
	{
		const TSharedPtr<SWidget> CachedSlate = Widget.GetCachedWidget();
		if (!CachedSlate.IsValid() || !CachedSlate->GetVisibility().IsVisible())
		{
			return INDEX_NONE;
		}
		return CachedSlate->GetPersistentState().LayerId;
	}
}

const TCHAR* LexToString(ECommonUIOverlayState State)
{
	switch (State)
	{
	case ECommonUIOverlayState::Leafmost:                   return TEXT("Leafmost");
	case ECommonUIOverlayState::ActiveRootBoundary:          return TEXT("ActiveRoot");
	case ECommonUIOverlayState::Activated:                   return TEXT("Activated");
	case ECommonUIOverlayState::ActivatedOutsideActiveRoot:  return TEXT("ActivatedOutsideActiveRoot");
	case ECommonUIOverlayState::Deactivated:                 return TEXT("Deactivated");
	case ECommonUIOverlayState::DesiredFocusTarget:          return TEXT("DesiredFocus");
	case ECommonUIOverlayState::SlateFocus:                  return TEXT("SlateFocus");
	default:                                                 return TEXT("Unknown");
	}
}

void ClassifyOverlayEntries(const FCommonUIClassificationInput& Input, TArray<FCommonUIOverlayEntry>& OutEntries)
{
	const FString PlayerSuffix = Input.bLabelPlayerIndex
		? FString::Printf(TEXT(" [P%d]"), Input.LocalPlayerIndex)
		: FString();

	const int32 FirstActivatableIndex = OutEntries.Num();
	for (const FCommonUIClassificationWidget& Candidate : Input.Widgets)
	{
		if (!Candidate.Widget)
		{
			continue;
		}

		const bool bIsLeafmost = Candidate.Widget == Input.Leafmost;
		if (Input.bLeafmostOnly && !bIsLeafmost)
		{
			continue;
		}

		const bool bIsActivated = Candidate.Widget->IsActivated();
		if (!bIsActivated && !Input.bIncludeInactive)
		{
			continue;
		}

		ECommonUIOverlayState State = ECommonUIOverlayState::Deactivated;
		if (bIsLeafmost)
		{
			State = ECommonUIOverlayState::Leafmost;
		}
		else if (!Input.ActiveRootWidgetName.IsEmpty() && Candidate.Widget->GetName() == Input.ActiveRootWidgetName)
		{
			State = ECommonUIOverlayState::ActiveRootBoundary;
		}
		else if (bIsActivated)
		{
			State = Candidate.bIsInActiveRoot
				? ECommonUIOverlayState::Activated
				: ECommonUIOverlayState::ActivatedOutsideActiveRoot;
		}

		FCommonUIOverlayEntry& Entry = OutEntries.AddDefaulted_GetRef();
		Entry.UMGWidget = Candidate.Widget;
		Entry.State = State;
		Entry.PaintLayer = Candidate.PaintLayer;
		Entry.bSupportsActivationFocus = Candidate.Widget->SupportsActivationFocus();
		Entry.Label = FString::Printf(TEXT("%s (%s) %s [%s]%s"),
			*Candidate.Widget->GetName(),
			*Candidate.Widget->GetClass()->GetName(),
			LexToString(State),
			Entry.bSupportsActivationFocus ? TEXT("ActivationFocus") : TEXT("NoActivationFocus"),
			*PlayerSuffix);
	}

	// Ascending, so the widget CommonUI treats as topmost is also outlined last and therefore on
	// top. Stable so that widgets the router has not painted (INDEX_NONE) keep their gathered order.
	TArrayView<FCommonUIOverlayEntry> ActivatableEntries(OutEntries.GetData() + FirstActivatableIndex, OutEntries.Num() - FirstActivatableIndex);
	ActivatableEntries.StableSort([](const FCommonUIOverlayEntry& A, const FCommonUIOverlayEntry& B)
		{
			return A.PaintLayer < B.PaintLayer;
		});

	if (Input.DesiredFocusTarget)
	{
		FCommonUIOverlayEntry& Entry = OutEntries.AddDefaulted_GetRef();
		Entry.UMGWidget = Input.DesiredFocusTarget;
		Entry.State = ECommonUIOverlayState::DesiredFocusTarget;
		Entry.Label = FString::Printf(TEXT("%s DesiredFocus%s"), *Input.DesiredFocusTarget->GetName(), *PlayerSuffix);
	}

	if (Input.FocusedSlateWidget.IsValid())
	{
		FCommonUIOverlayEntry& Entry = OutEntries.AddDefaulted_GetRef();
		Entry.SlateWidget = Input.FocusedSlateWidget;
		Entry.State = ECommonUIOverlayState::SlateFocus;
		Entry.Label = FString::Printf(TEXT("%s SlateFocus%s"), *Input.FocusedSlateWidget->GetTypeAsString(), *PlayerSuffix);
	}
}

FSlateRect PlaceOverlayLabel(
	const FSlateRect& TargetRect,
	const FVector2f& LabelSize,
	const FVector2f& OverlayLocalSize,
	const TArray<FSlateRect>& OccupiedRects)
{
	using namespace CommonUITreeVisualizerPrivate;

	// Above the outline reads best, since it points down at what it names. Inside-top is the fallback
	// for a widget flush against the viewport edge: still attached to the right outline, still on
	// screen. Below-top covers the case where even inside-top would clip.
	const float AboveY = TargetRect.Top - LabelSize.Y - LabelGap;
	const float InsideY = TargetRect.Top + LabelGap;
	const float BelowY = TargetRect.Bottom + LabelGap;

	TArray<float, TInlineAllocator<3>> CandidateYs;
	if (AboveY >= 0.0f)
	{
		CandidateYs.Add(AboveY);
	}
	CandidateYs.Add(InsideY);
	CandidateYs.Add(BelowY);

	// Clamp X before testing overlap: a label shifted left to fit on screen may collide with
	// something the unclamped position would have cleared.
	const float MaxX = FMath::Max(0.0f, OverlayLocalSize.X - LabelSize.X);
	const float LabelX = FMath::Clamp(static_cast<float>(TargetRect.Left), 0.0f, MaxX);
	const float MaxY = FMath::Max(0.0f, OverlayLocalSize.Y - LabelSize.Y);

	const auto IsFree = [&OccupiedRects](const FSlateRect& Candidate)
		{
			for (const FSlateRect& Occupied : OccupiedRects)
			{
				if (FSlateRect::DoRectanglesIntersect(Candidate, Occupied))
				{
					return false;
				}
			}
			return true;
		};

	for (float CandidateY : CandidateYs)
	{
		const float ClampedY = FMath::Clamp(CandidateY, 0.0f, MaxY);
		const FSlateRect Candidate(LabelX, ClampedY, LabelX + LabelSize.X, ClampedY + LabelSize.Y);
		if (IsFree(Candidate))
		{
			return Candidate;
		}
	}

	// Every anchor is taken, so stack downward from the preferred one. Stepping by a full label
	// height plus the gap means each attempt clears the row that rejected the last one.
	const float StepY = LabelSize.Y + LabelGap;
	const float StartY = FMath::Clamp(CandidateYs[0], 0.0f, MaxY);
	const int32 MaxSteps = LabelSize.Y > 0.0f
		? FMath::Max(1, FMath::CeilToInt(OverlayLocalSize.Y / StepY))
		: 1;
	for (int32 Step = 1; Step <= MaxSteps; ++Step)
	{
		const float StackedY = StartY + (Step * StepY);
		if (StackedY > MaxY)
		{
			break;
		}
		const FSlateRect Candidate(LabelX, StackedY, LabelX + LabelSize.X, StackedY + LabelSize.Y);
		if (IsFree(Candidate))
		{
			return Candidate;
		}
	}

	// Nowhere is clear. Drawing at the preferred anchor keeps the label attached to its outline;
	// overlapping text is worse than none only if it hides a finding, and the caller has already
	// ordered high-priority labels first.
	return FSlateRect(LabelX, StartY, LabelX + LabelSize.X, StartY + LabelSize.Y);
}

/**
 * Draws the classified outlines over the whole viewport.
 *
 * Hit-test invisible so it can never intercept or perturb the input routing being debugged, which
 * is the whole point of the tool.
 */
class SCommonUIDebugOverlay : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCommonUIDebugOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedRef<FCommonUIOverlayData> InData)
	{
		Data = InData;
		SetVisibility(EVisibility::HitTestInvisible);
	}

private:
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		using namespace CommonUITreeVisualizerPrivate;

		const FSlateBrush* BorderBrush = FCoreStyle::Get().GetBrush(TEXT("Debug.Border"));
		const FSlateBrush* PlateBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
		const FSlateFontInfo LabelFont = FCoreStyle::GetDefaultFontStyle("Regular", LabelFontSize);
		const FSlateFontInfo LegendFont = FCoreStyle::GetDefaultFontStyle("Regular", LegendFontSize);
		const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();

		// Outline rects come back in absolute space; the overlay's own layout transform maps them
		// into the local space the draw elements are built in.
		const FSlateLayoutTransform AbsoluteToOverlayLocal = Inverse(AllottedGeometry.GetAccumulatedLayoutTransform());
		const FVector2f OverlayLocalSize = AllottedGeometry.GetLocalSize();

		// Labels are placed after every outline is known so that reserving space for one label cannot
		// push a later outline's label off its own widget.
		struct FPendingLabel
		{
			const FCommonUIOverlayEntry* Entry = nullptr;
			FSlateRect LocalRect;
		};
		TArray<FPendingLabel> PendingLabels;

		int32 CurrentLayer = LayerId;
		for (const FCommonUIOverlayEntry& Entry : Data->Entries)
		{
			TSharedPtr<SWidget> TargetWidget = Entry.SlateWidget.Pin();
			if (!TargetWidget.IsValid())
			{
				if (const UWidget* UMGWidget = Entry.UMGWidget.Get())
				{
					TargetWidget = UMGWidget->GetCachedWidget();
				}
			}
			if (!TargetWidget.IsValid())
			{
				continue;
			}

			const FSlateRect AbsoluteRect = TargetWidget->GetPaintSpaceGeometry().GetLayoutBoundingRect();
			const FVector2f LocalTopLeft = TransformPoint(AbsoluteToOverlayLocal, FVector2f(AbsoluteRect.GetTopLeft()));
			const FVector2f LocalSize = TransformVector(AbsoluteToOverlayLocal, FVector2f(AbsoluteRect.GetSize()));
			if (LocalSize.X <= 0.0f || LocalSize.Y <= 0.0f)
			{
				continue;
			}

			const FLinearColor Color = GetStateColor(Entry.State);
			const float Thickness = GetStateThickness(Entry.State);
			const float HaloThickness = GetStateHaloThickness(Entry.State);

			if (IsDashedOutline(Entry.State))
			{
				// Inset by half the stroke so the dashes sit inside the widget's rect like the box rings do.
				const FVector2f Inset(Thickness * 0.5f, Thickness * 0.5f);
				const FVector2f Min = LocalTopLeft + Inset;
				const FVector2f Max = LocalTopLeft + LocalSize - Inset;
				FSlateDrawElement::MakeDashedLines(
					OutDrawElements,
					++CurrentLayer,
					AllottedGeometry.ToPaintGeometry(),
					{ Min, FVector2f(Max.X, Min.Y), Max, FVector2f(Min.X, Max.Y), Min },
					ESlateDrawEffect::None,
					Color,
					Thickness,
					DashLengthPx);
			}
			else
			{
				// A box brush border renders one ring per element; MakeLines would need four. Rings are
				// walked from the outside in, so the halo lands on both sides of the colored band.
				const auto DrawRing = [&OutDrawElements, &CurrentLayer, &AllottedGeometry, &LocalSize, &LocalTopLeft, BorderBrush](float Inset, const FLinearColor& RingColor)
					{
						FSlateDrawElement::MakeBox(
							OutDrawElements,
							++CurrentLayer,
							AllottedGeometry.ToPaintGeometry(LocalSize - FVector2f(Inset * 2.0f, Inset * 2.0f), FSlateLayoutTransform(LocalTopLeft + FVector2f(Inset, Inset))),
							BorderBrush,
							ESlateDrawEffect::None,
							RingColor);
					};

				for (float Inset = -HaloThickness; Inset < 0.0f; Inset += 1.0f)
				{
					DrawRing(Inset, HaloColor);
				}
				for (float Inset = 0.0f; Inset < Thickness; Inset += 1.0f)
				{
					DrawRing(Inset, Color);
				}
				for (float Inset = Thickness; Inset < Thickness + HaloThickness; Inset += 1.0f)
				{
					DrawRing(Inset, HaloColor);
				}
			}

			if (Data->bShowLabels)
			{
				FPendingLabel& Pending = PendingLabels.AddDefaulted_GetRef();
				Pending.Entry = &Entry;
				Pending.LocalRect = FSlateRect(
					LocalTopLeft.X, LocalTopLeft.Y,
					LocalTopLeft.X + LocalSize.X, LocalTopLeft.Y + LocalSize.Y);
			}
		}

		// Stable sort so that when labels do compete, the states the debugger came looking for get the
		// readable positions and the ambient deactivated ones absorb the displacement. Within a
		// priority, the topmost widget's label is placed first: it is the one the user is looking at.
		PendingLabels.StableSort([](const FPendingLabel& A, const FPendingLabel& B)
			{
				const bool bALowPriority = IsLowPriorityLabel(A.Entry->State);
				const bool bBLowPriority = IsLowPriorityLabel(B.Entry->State);
				if (bALowPriority != bBLowPriority)
				{
					return !bALowPriority;
				}
				return A.Entry->PaintLayer > B.Entry->PaintLayer;
			});

		// The legend occupies the top-left corner unconditionally, so seeding it as occupied keeps
		// labels from being drawn underneath it.
		TArray<FSlateRect> OccupiedRects;
		if (Data->LegendLines.Num() > 0)
		{
			float LegendWidth = 0.0f;
			for (const FString& Line : Data->LegendLines)
			{
				LegendWidth = FMath::Max(LegendWidth, static_cast<float>(FontMeasure->Measure(Line, LegendFont).X));
			}
			OccupiedRects.Add(FSlateRect(
				LegendMargin, LegendMargin,
				LegendMargin + LegendWidth + (LabelPaddingX * 2.0f),
				LegendMargin + (Data->LegendLines.Num() * LegendLineHeight)));
		}

		for (const FPendingLabel& Pending : PendingLabels)
		{
			const FVector2f TextSize(FontMeasure->Measure(Pending.Entry->Label, LabelFont));
			const FVector2f PlateSize = TextSize + FVector2f(LabelPaddingX * 2.0f, LabelPaddingY * 2.0f);
			const FSlateRect PlateRect = PlaceOverlayLabel(Pending.LocalRect, PlateSize, OverlayLocalSize, OccupiedRects);
			OccupiedRects.Add(PlateRect);

			const FVector2f PlateTopLeft(PlateRect.Left, PlateRect.Top);
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				++CurrentLayer,
				AllottedGeometry.ToPaintGeometry(PlateSize, FSlateLayoutTransform(PlateTopLeft)),
				PlateBrush,
				ESlateDrawEffect::None,
				LabelBackgroundColor);

			FSlateDrawElement::MakeText(
				OutDrawElements,
				++CurrentLayer,
				AllottedGeometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(PlateTopLeft + FVector2f(LabelPaddingX, LabelPaddingY))),
				Pending.Entry->Label,
				LabelFont,
				ESlateDrawEffect::None,
				GetLabelColor(*Pending.Entry));
		}

		float LegendY = LegendMargin;
		for (const FString& Line : Data->LegendLines)
		{
			const FVector2f LineSize(FontMeasure->Measure(Line, LegendFont));
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				++CurrentLayer,
				AllottedGeometry.ToPaintGeometry(
					LineSize + FVector2f(LabelPaddingX * 2.0f, 0.0f),
					FSlateLayoutTransform(FVector2f(LegendMargin, LegendY))),
				PlateBrush,
				ESlateDrawEffect::None,
				LabelBackgroundColor);

			FSlateDrawElement::MakeText(
				OutDrawElements,
				++CurrentLayer,
				AllottedGeometry.ToPaintGeometry(
					LineSize,
					FSlateLayoutTransform(FVector2f(LegendMargin + LabelPaddingX, LegendY))),
				Line,
				LegendFont,
				ESlateDrawEffect::None,
				FLinearColor::White);
			LegendY += LegendLineHeight;
		}

		return CurrentLayer;
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D::ZeroVector;
	}

	TSharedPtr<FCommonUIOverlayData> Data;
};

FCommonUITreeVisualizer& FCommonUITreeVisualizer::Get()
{
	static FCommonUITreeVisualizer Instance;
	return Instance;
}

bool FCommonUITreeVisualizer::Enable(UWorld* TargetWorld, const FCommonUIVisualizerConfig& InConfig, FString& OutError)
{
	check(IsInGameThread());

	if (!CommonUIQuery::ResolvePIEWorld())
	{
		OutError = TEXT("No PIE session is running. Start PIE first.");
		return false;
	}
	if (TargetWorld && !TargetWorld->IsPlayInEditor())
	{
		OutError = TEXT("That world is not part of the PIE session.");
		return false;
	}

	const int32 ExistingIndex = FindTargetIndexForWorld(TargetWorld);
	if (ExistingIndex != INDEX_NONE)
	{
		Targets[ExistingIndex].Config = InConfig;
	}
	else
	{
		FCommonUIVisualizerTarget& Target = Targets.AddDefaulted_GetRef();
		Target.World = TargetWorld;
		Target.Config = InConfig;
	}
	SyncOverlays();

	// A target whose window has no viewport draws nothing, so it is reported as the failure it is
	// rather than left switched on and blank. Only that target is dropped: other windows are unaffected.
	const bool bHasOverlay = TargetWorld ? FindOverlayIndexForWorld(TargetWorld) != INDEX_NONE : Overlays.Num() > 0;
	if (!bHasOverlay)
	{
		Targets.RemoveAt(FindTargetIndexForWorld(TargetWorld));
		UpdateHooks();
		OutError = TargetWorld
			? TEXT("That PIE instance has no game viewport to host the overlay.")
			: TEXT("The PIE session has no game viewport to host the overlay.");
		return false;
	}

	UpdateHooks();
	Refresh(0.0f);
	return true;
}

void FCommonUITreeVisualizer::Disable(UWorld* TargetWorld)
{
	check(IsInGameThread());

	if (TargetWorld)
	{
		PinSessionTargetToInstances();
		Targets.RemoveAll([TargetWorld](const FCommonUIVisualizerTarget& Target)
			{
				return Target.World.Get() == TargetWorld;
			});
	}
	else
	{
		Targets.Reset();
	}

	SyncOverlays();
	UpdateHooks();
}

bool FCommonUITreeVisualizer::IsEnabled(const UWorld* TargetWorld) const
{
	return TargetWorld ? FindConfigForWorld(TargetWorld) != nullptr : Targets.Num() > 0;
}

void FCommonUITreeVisualizer::UpdateHooks()
{
	const bool bWanted = Targets.Num() > 0;
	if (bWanted == RefreshTickerHandle.IsValid())
	{
		return;
	}

	if (bWanted)
	{
		// The overlay must never outlive the session whose widgets it points at.
		EndPIEHandle = UE::Editor::PIE::OnEnd.AddRaw(this, &FCommonUITreeVisualizer::HandleEndPIE);
		RefreshTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FCommonUITreeVisualizer::Refresh),
			CommonUITreeVisualizerPrivate::RefreshSeconds);
	}
	else
	{
		FTSTicker::GetCoreTicker().RemoveTicker(RefreshTickerHandle);
		RefreshTickerHandle.Reset();
		UE::Editor::PIE::OnEnd.Remove(EndPIEHandle);
		EndPIEHandle.Reset();
	}
}

void FCommonUITreeVisualizer::PinSessionTargetToInstances()
{
	const int32 SessionIndex = FindTargetIndexForWorld(nullptr);
	if (SessionIndex == INDEX_NONE)
	{
		return;
	}

	const FCommonUIVisualizerConfig SessionConfig = Targets[SessionIndex].Config;
	Targets.RemoveAt(SessionIndex);

	TArray<UWorld*> PIEWorlds;
	CommonUIQuery::GatherPIEWorlds(PIEWorlds);
	for (UWorld* PIEWorld : PIEWorlds)
	{
		if (FindTargetIndexForWorld(PIEWorld) == INDEX_NONE)
		{
			FCommonUIVisualizerTarget& Target = Targets.AddDefaulted_GetRef();
			Target.World = PIEWorld;
			Target.Config = SessionConfig;
		}
	}
}

int32 FCommonUITreeVisualizer::FindTargetIndexForWorld(const UWorld* World) const
{
	return Targets.IndexOfByPredicate([World](const FCommonUIVisualizerTarget& Target)
		{
			// A target whose world has been destroyed must not answer for the session-wide one, which
			// is the only target that is null on purpose.
			return World ? Target.World.Get() == World : Target.World.IsExplicitlyNull();
		});
}

const FCommonUIVisualizerConfig* FCommonUITreeVisualizer::FindConfigForWorld(const UWorld* World) const
{
	// An explicit target outranks the session-wide one, which only covers windows nobody named.
	const int32 ExplicitIndex = World ? FindTargetIndexForWorld(World) : INDEX_NONE;
	if (ExplicitIndex != INDEX_NONE)
	{
		return &Targets[ExplicitIndex].Config;
	}

	const int32 SessionIndex = FindTargetIndexForWorld(nullptr);
	return SessionIndex != INDEX_NONE ? &Targets[SessionIndex].Config : nullptr;
}

bool FCommonUITreeVisualizer::AddOverlayForWorld(UWorld& World, const FCommonUIVisualizerConfig& InConfig)
{
	UGameViewportClient* GameViewport = World.GetGameViewport();
	if (!GameViewport)
	{
		return false;
	}

	FCommonUIOverlayInstance Instance;
	Instance.World = &World;
	Instance.GameViewport = GameViewport;
	Instance.Config = InConfig;
	Instance.Data = MakeShared<FCommonUIOverlayData>();
	Instance.Data->bShowLabels = InConfig.bShowLabels;
	Instance.Overlay = SNew(SCommonUIDebugOverlay, Instance.Data.ToSharedRef());

	// Menus and tooltips defer their painting to the end of the window pass, so no ZOrder within the
	// viewport overlay can draw over an open combo box or context menu. Deferring the same way puts the
	// outlines in that final pass too, where being added last wins.
	Instance.OverlayHost = SNew(SPopup)
		[
			Instance.Overlay.ToSharedRef()
		];
	GameViewport->AddViewportWidgetContent(Instance.OverlayHost.ToSharedRef(), CommonUITreeVisualizerPrivate::OverlayZOrder);

	Overlays.Add(MoveTemp(Instance));
	return true;
}

void FCommonUITreeVisualizer::RemoveOverlay(FCommonUIOverlayInstance& Instance)
{
	if (Instance.OverlayHost.IsValid())
	{
		// The viewport this overlay was added to, not a re-resolved one: on EndPIE its world may
		// already be gone, in which case the viewport tore the overlay down with it.
		if (UGameViewportClient* GameViewport = Instance.GameViewport.Get())
		{
			GameViewport->RemoveViewportWidgetContent(Instance.OverlayHost.ToSharedRef());
		}
		Instance.OverlayHost.Reset();
	}
	Instance.Overlay.Reset();
	Instance.Data.Reset();
}

int32 FCommonUITreeVisualizer::FindOverlayIndexForWorld(const UWorld* World) const
{
	if (!World)
	{
		return INDEX_NONE;
	}

	return Overlays.IndexOfByPredicate([World](const FCommonUIOverlayInstance& Instance)
		{
			return Instance.World.Get() == World;
		});
}

void FCommonUITreeVisualizer::SyncOverlays()
{
	Targets.RemoveAll([](const FCommonUIVisualizerTarget& Target)
		{
			return !Target.World.IsExplicitlyNull() && !Target.World.IsValid();
		});

	for (int32 Index = Overlays.Num() - 1; Index >= 0; --Index)
	{
		const bool bWanted = Overlays[Index].World.IsValid()
			&& Overlays[Index].GameViewport.IsValid()
			&& FindConfigForWorld(Overlays[Index].World.Get()) != nullptr;
		if (!bWanted)
		{
			RemoveOverlay(Overlays[Index]);
			Overlays.RemoveAt(Index);
		}
	}

	// Run every refresh rather than only on enable: PIE brings its clients up one at a time, so a
	// window that had no viewport yet when the overlay was switched on still gets one.
	TArray<UWorld*> PIEWorlds;
	CommonUIQuery::GatherPIEWorlds(PIEWorlds);
	for (UWorld* PIEWorld : PIEWorlds)
	{
		const FCommonUIVisualizerConfig* WorldConfig = FindConfigForWorld(PIEWorld);
		if (!WorldConfig)
		{
			continue;
		}

		const int32 OverlayIndex = FindOverlayIndexForWorld(PIEWorld);
		if (OverlayIndex == INDEX_NONE)
		{
			AddOverlayForWorld(*PIEWorld, *WorldConfig);
		}
		else
		{
			Overlays[OverlayIndex].Config = *WorldConfig;
		}
	}
}

bool FCommonUITreeVisualizer::Refresh(float DeltaTime)
{
	SyncOverlays();

	FString UnusedError;
	TArray<int32> PlayerIndices;
	CommonUIQuery::ResolvePlayerIndices(INDEX_NONE, PlayerIndices, UnusedError);

	// Players are bucketed by window before any are classified, so each overlay knows up front how
	// many players it is about to show and can label them only when more than one shares it.
	TArray<TArray<int32>> PlayerIndicesByOverlay;
	PlayerIndicesByOverlay.SetNum(Overlays.Num());
	for (int32 PlayerIndex : PlayerIndices)
	{
		const ULocalPlayer* LocalPlayer = CommonUIQuery::FindLocalPlayerByIndex(PlayerIndex);
		const int32 OverlayIndex = FindOverlayIndexForWorld(LocalPlayer ? LocalPlayer->GetWorld() : nullptr);
		if (OverlayIndex != INDEX_NONE)
		{
			PlayerIndicesByOverlay[OverlayIndex].Add(PlayerIndex);
		}
	}

	for (int32 OverlayIndex = 0; OverlayIndex < Overlays.Num(); ++OverlayIndex)
	{
		const TArray<int32>& OverlayPlayerIndices = PlayerIndicesByOverlay[OverlayIndex];
		const FCommonUIVisualizerConfig& OverlayConfig = Overlays[OverlayIndex].Config;

		TArray<FCommonUIOverlayEntry> Entries;
		TArray<FString> LegendLines;
		if (OverlayConfig.bShowLegend)
		{
			CommonUITreeVisualizerPrivate::BuildLegend(OverlayConfig, LegendLines);
		}

		for (int32 PlayerIndex : OverlayPlayerIndices)
		{
			UCommonUIActionRouterBase* Router = CommonUIQuery::FindRouterForPlayer(PlayerIndex, UnusedError);
			if (!Router)
			{
				continue;
			}

			FCommonUIClassificationInput Input;
			Input.LocalPlayerIndex = PlayerIndex;
			Input.bIncludeInactive = OverlayConfig.bIncludeInactive;
			Input.bLeafmostOnly = OverlayConfig.bLeafmostOnly;
			Input.bLabelPlayerIndex = OverlayPlayerIndices.Num() > 1;
			Input.Leafmost = Router->GetLeafmostActivatableWidget();
			Input.FocusedSlateWidget = CommonUIQuery::FindFocusedSlateWidget(PlayerIndex);
			if (const UCommonActivatableWidget* Leafmost = Input.Leafmost)
			{
				Input.DesiredFocusTarget = Leafmost->GetDesiredFocusTarget();
			}

#if !UE_BUILD_SHIPPING
			for (const UCommonUIActionRouterBase::FDebugRootNodeInfo& RootNode : Router->GetRootNodesDebugInfo())
			{
				if (RootNode.bIsActiveRoot)
				{
					Input.ActiveRootWidgetName = RootNode.WidgetName;
					break;
				}
			}
#endif // !UE_BUILD_SHIPPING

			TArray<UCommonActivatableWidget*> LiveWidgets;
			CommonUIQuery::GatherLiveActivatableWidgets(PlayerIndex, LiveWidgets);
			Input.Widgets.Reserve(LiveWidgets.Num());
			for (UCommonActivatableWidget* Widget : LiveWidgets)
			{
				FCommonUIClassificationWidget& Candidate = Input.Widgets.AddDefaulted_GetRef();
				Candidate.Widget = Widget;
				Candidate.bIsInActiveRoot = Router->IsWidgetInActiveRoot(Widget);
				Candidate.PaintLayer = CommonUITreeVisualizerPrivate::ResolvePaintLayer(*Widget);
			}

			ClassifyOverlayEntries(Input, Entries);

			if (OverlayConfig.bShowLegend)
			{
				LegendLines.Add(FString::Printf(TEXT("P%d: mode=%s device=%s"),
					PlayerIndex,
					*CommonUIQuery::InputModeToString(Router->GetActiveInputMode()),
					*CommonUIQuery::InputTypeToString(Router->GetInputSubsystem().GetCurrentInputType())));
			}
		}

		FCommonUIOverlayData& OverlayData = *Overlays[OverlayIndex].Data;
		OverlayData.Entries = MoveTemp(Entries);
		OverlayData.LegendLines = MoveTemp(LegendLines);
		OverlayData.bShowLabels = OverlayConfig.bShowLabels;
	}
	return true;
}

void FCommonUITreeVisualizer::HandleEndPIE(bool bIsSimulating)
{
	Disable();
}
