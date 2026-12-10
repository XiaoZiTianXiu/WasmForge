// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingTool.h"

#include "Framework/Application/SlateApplication.h"
#include "TimePosing/TimePosingData.h"
#include "TimePosing/TimePosingSettings.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "TimePosingTool"

namespace UE::AIE::TimePosing
{
	namespace Private
	{
		/** @return the anchor on the opposite side of the layout (FarLeft<->FarRight, MiddleLeft<->MiddleRight). */
		static EAnchor GetOppositeAnchor(EAnchor InAnchor)
		{
			switch (InAnchor)
			{
			case EAnchor::FarLeft:     return EAnchor::FarRight;
			case EAnchor::FarRight:    return EAnchor::FarLeft;
			case EAnchor::MiddleLeft:  return EAnchor::MiddleRight;
			case EAnchor::MiddleRight: return EAnchor::MiddleLeft;
			}
			return InAnchor;
		}

		/**
		 * @return how many TickResolution ticks fit in one DisplayRate frame, clamped to 1.
		 * Non-integer ratios (e.g. 24000fps ticks vs 29.97fps display) are rounded to nearest;
		 * the rare drift introduced by that rounding is bounded by half a display frame and is
		 * dominated by the user's drag precision anyway.
		 */
		static int32 ComputeTicksPerDisplayFrame(FFrameRate InTickResolution, FFrameRate InDisplayRate)
		{
			const double DisplayDecimal = InDisplayRate.AsDecimal();
			if (DisplayDecimal <= 0.0)
			{
				return 1;
			}
			return FMath::Max(1, FMath::RoundToInt(InTickResolution.AsDecimal() / DisplayDecimal));
		}

		/** @return true when the link mode is Link Around Range. */
		static bool IsRangeLinked()
		{
			const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
			return Settings && Settings->LinkMode == ETimePosingLinkMode::AroundRange;
		}

		/** @return true for FarLeft / FarRight. */
		static bool IsFarAnchor(EAnchor InAnchor)
		{
			return InAnchor == EAnchor::FarLeft || InAnchor == EAnchor::FarRight;
		}
	}

	FTimePosingTool::FTimePosingTool() = default;

	FTimePosingTool::~FTimePosingTool()
	{
		Shutdown();
	}

	void FTimePosingTool::Initialize(FFrameNumber InCenterTime, FFrameRate InTickResolution, FFrameRate InDisplayRate)
	{
		const bool bFirstTime = !Data.IsValid();
		if (bFirstTime)
		{
			Data.Reset(NewObject<UTimePosingData>());
		}

		// Always refresh the display rate - the focused MovieScene's rate may have changed since
		// the previous Initialize call even when the data UObject already exists.
		Data->SetTicksPerDisplayFrame(Private::ComputeTicksPerDisplayFrame(InTickResolution, InDisplayRate));

		if (!bFirstTime)
		{
			return;
		}

		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		const double TimePoseCenterWidth = Settings ? Settings->TimePoseCenterWidth : 0.0;
		const double TimePoseFalloffWidth = Settings ? Settings->TimePoseFalloffWidth : 0.5;
		const FFrameNumber CenterHalfTicks = InTickResolution.AsFrameNumber(TimePoseCenterWidth * 0.5);
		const FFrameNumber FalloffTicks    = InTickResolution.AsFrameNumber(TimePoseFalloffWidth);

		// The falloff curve is not seeded - ComputeWeight reads it live from UTimePosingSettings.
		Data->SeedAroundCenter(InCenterTime, CenterHalfTicks, FalloffTicks);
	}

	void FTimePosingTool::SetDisplayRate(FFrameRate InTickResolution, FFrameRate InDisplayRate)
	{
		if (Data.IsValid())
		{
			Data->SetTicksPerDisplayFrame(Private::ComputeTicksPerDisplayFrame(InTickResolution, InDisplayRate));
		}
	}

	void FTimePosingTool::Shutdown()
	{
		CancelDrag();
		Data.Reset();
	}

	TOptional<EAnchor> FTimePosingTool::HitTest(
		double InMouseLocalX,
		double InMouseLocalY,
		double InWidgetLocalHeight,
		const TFunction<double(FFrameNumber)>& InFrameToLocalPixelX,
		double InHitHalfWidthPixels) const
	{
		if (!Data || !InFrameToLocalPixelX)
		{
			return TOptional<EAnchor>();
		}

		// Mouse must be within the widget's vertical extent.
		if (InMouseLocalY < 0.0 || InMouseLocalY > InWidgetLocalHeight)
		{
			return TOptional<EAnchor>();
		}

		const EAnchor Candidates[] = { EAnchor::FarLeft, EAnchor::MiddleLeft, EAnchor::MiddleRight, EAnchor::FarRight };

		// Prefer the closer anchor when two are near each other (e.g. neighbors at minimum gap).
		TOptional<EAnchor> Best;
		double BestDistance = InHitHalfWidthPixels + 1.0;

		// Far anchors follow the Sequencer range in Link Around Range mode and are not grabbable.
		const bool bSkipFarAnchors = Private::IsRangeLinked();

		for (EAnchor Anchor : Candidates)
		{
			if (bSkipFarAnchors && Private::IsFarAnchor(Anchor))
			{
				continue;
			}
			const double AnchorX = InFrameToLocalPixelX(Data->GetAnchorTime(Anchor));
			const double Distance = FMath::Abs(InMouseLocalX - AnchorX);
			if (Distance <= InHitHalfWidthPixels && Distance < BestDistance)
			{
				Best = Anchor;
				BestDistance = Distance;
			}
		}

		return Best;
	}

	void FTimePosingTool::BeginDrag(EAnchor InAnchor, FFrameNumber InMouseStartFrame)
	{
		if (!Data || ActiveDragAnchor.IsSet())
		{
			return;
		}
		if (Private::IsRangeLinked() && Private::IsFarAnchor(InAnchor))
		{
			return;
		}

		ActiveTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("MoveTimePosingAnchor", "Move Time Posing Anchor"));
		Data->Modify();

		ActiveDragAnchor = InAnchor;
		DragStartAnchorTime = Data->GetAnchorTime(InAnchor);
		DragStartOppositeAnchorTime = Data->GetAnchorTime(Private::GetOppositeAnchor(InAnchor));
		DragStartMouseFrame = InMouseStartFrame;
	}

	void FTimePosingTool::UpdateDrag(FFrameNumber InCurrentFrame)
	{
		if (!Data || !ActiveDragAnchor.IsSet())
		{
			return;
		}

		// The drag is grab-relative: the anchor follows the mouse delta from where the drag began.
		const int32 DeltaTicks = InCurrentFrame.Value - DragStartMouseFrame.Value;
		const FFrameNumber Requested(DragStartAnchorTime.Value + DeltaTicks);

		// Link Around Range: a middle drag edits its half-width around the current frame; no swapping.
		if (Private::IsRangeLinked())
		{
			const EAnchor MovedAnchor = Data->MoveRangeLinkedMiddle(*ActiveDragAnchor, Requested);
			if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown())
			{
				Data->MoveRangeLinkedMiddle(Private::GetOppositeAnchor(MovedAnchor), FFrameNumber(DragStartOppositeAnchorTime.Value - DeltaTicks), /*bInAllowStackedRedirect=*/ false);
			}
			ActiveDragAnchor = MovedAnchor;
			return;
		}

		const EAnchor FinalAnchor = Data->MoveAnchor(*ActiveDragAnchor, Requested);

		// Shift-mirror: drag the opposite anchor by -DeltaTicks so a symmetric layout stays
		// symmetric. Each MoveAnchor call clamps independently against its own neighbors, so
		// when one side hits a limit the other keeps moving. The opposite-anchor delta is
		// always computed from the original DragStartOppositeAnchorTime, which keeps the
		// mirror referenced to drag start even if the user toggles Shift mid-drag. Use the
		// post-swap FinalAnchor for the opposite-side lookup so the mirror tracks the anchor
		// the user is now visually controlling.
		if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown())
		{
			const EAnchor Opposite = Private::GetOppositeAnchor(FinalAnchor);
			const FFrameNumber OppositeRequested(DragStartOppositeAnchorTime.Value - DeltaTicks);
			Data->MoveAnchor(Opposite, OppositeRequested);
		}

		// Track the data's view of "which anchor the cursor is steering" so subsequent frames
		// pick up where this one left off after a Middle<->Middle swap.
		ActiveDragAnchor = FinalAnchor;
	}

	void FTimePosingTool::EndDrag()
	{
		if (!ActiveDragAnchor.IsSet())
		{
			return;
		}

		ActiveDragAnchor.Reset();
		ActiveTransaction.Reset();
	}

	void FTimePosingTool::CancelDrag()
	{
		if (!ActiveDragAnchor.IsSet())
		{
			return;
		}

		if (ActiveTransaction)
		{
			ActiveTransaction->Cancel();
			ActiveTransaction.Reset();
		}
		ActiveDragAnchor.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
