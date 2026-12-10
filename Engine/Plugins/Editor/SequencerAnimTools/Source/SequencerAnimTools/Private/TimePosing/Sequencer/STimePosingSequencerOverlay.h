// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"
#include "Templates/SharedPointer.h"
#include "TimePosing/TimePosingInteractionAdapter.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

class FSequencerSectionPainter;
class ISequencer;

namespace UE::AIE::TimePosing
{
	class FTimePosingSequencerExtension;
	class FTimePosingTool;

	/** ISequencerModule section underlay painter: the Time Posing band above a section's background, below its keys. */
	int32 PaintSectionUnderlay(const TSharedRef<ISequencer>& InSequencer, FSequencerSectionPainter& InPainter);

	/**
	 * Slate overlay that paints Time Posing anchors on top of SSequencer's section area and
	 * handles mouse interaction to drag those anchors. Owned by SSequencer via the section-area
	 * SOverlay; instantiated by the factory we register on ISequencerModule.
	 *
	 * Resolves its FTimePosingTool through the Sequencer's FTimePosingSequencerExtension every
	 * call so we always see fresh data even if anchor times changed elsewhere. Visibility flips
	 * between Visible and Collapsed based on the extension's IsActive flag.
	 */
	class STimePosingSequencerOverlay : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(STimePosingSequencerOverlay) {}
			SLATE_ARGUMENT(TWeakPtr<ISequencer>, WeakSequencer)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);

		//~ Begin SWidget
		virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
		virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
		virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
		virtual void OnFocusLost(const FFocusEvent& InFocusEvent) override;
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(0.0, 0.0); }
		//~ End SWidget

	private:
		FTimePosingSequencerExtension* ResolveExtension() const;
		FTimePosingTool* ResolveTool() const;

		/** Build a Frame->Pixel mapping callable from the Sequencer's current view range. */
		TFunction<double(FFrameNumber)> MakeFrameToLocalPixelX(const FGeometry& InGeometry) const;
		/** Reverse of MakeFrameToLocalPixelX. */
		FFrameNumber LocalPixelXToFrame(const FGeometry& InGeometry, double InLocalX) const;

		EVisibility GetVisibilityFromExtension() const;

		/**
		 * True while the Sequencer "Scrub Time" hotkey (default B) is held. Queried from the engine's
		 * global, focus-independent input state - this leaf widget never receives key events itself.
		 * When held we keep the overlay HitTestInvisible so the click falls through to the time slider
		 * and scrubs, instead of grabbing an anchor (mirrors the curve editor's scrub suppression).
		 */
		bool IsScrubTimeKeyHeld() const;

		TWeakPtr<ISequencer> WeakSequencer;

		/** Shared paint + mouse + drag-threshold dispatcher; same one the curve editor adapter uses. */
		FTimePosingInteractionAdapter InteractionAdapter;

		/**
		 * Tracks whether the OS cursor was over (or close to) one of the four anchors as of the last
		 * Tick. Drives the visibility attribute: HitTestInvisible when false so clicks fall through to
		 * the time slider widget below; Visible when true so anchor drags reach us.
		 *
		 * This is the SimpleView fix - that host wraps the entire timeline (tick bar + keys area) in
		 * one overlay container, so a constantly-Visible leaf widget here would swallow time-slider
		 * scrubs. SSequencer host is unaffected (its overlay slot sits over the section area only),
		 * but the same attribute behavior is harmless there - off-anchor clicks just fall through to
		 * the track area for normal key selection.
		 */
		mutable bool bCursorIsNearAnchor = false;
	};
}
