// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "ScopedTransaction.h"
#include "TimePosing/TimePosingTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"

class UTimePosingData;

namespace UE::AIE::TimePosing
{
	/**
	 * View-agnostic controller for the Time Posing tool.
	 *
	 * Owns the UTimePosingData model. Provides hit-testing and drag operations
	 * driven by callables that convert between FFrameNumber and the host view's
	 * local pixel-X. Strictly no Slate types - that is what lets adapters for
	 * the Curve Editor, SimpleView (FToolableTimeline) and SSequencer share it.
	 */
	class FTimePosingTool : public TSharedFromThis<FTimePosingTool>
	{
	public:
		FTimePosingTool();
		~FTimePosingTool();

		/**
		 * Lazy-create the data UObject and seed the four anchors around InCenterTime.
		 *
		 * Widths come from UTimePosingSettings (TimePoseCenterWidth, TimePoseFalloffWidth in
		 * seconds) and are converted to ticks via InTickResolution. The settings.Falloff is
		 * applied to both sides. InDisplayRate is the focused MovieScene's display rate; the
		 * tool derives ticks-per-display-frame from it and pushes that onto the data UObject so
		 * MoveAnchor can snap and gap-check correctly. Subsequent calls are no-ops on the seed
		 * itself - the data persists for the life of this tool instance so user-dragged anchors
		 * survive SetActive toggles - but the display rate IS refreshed each call.
		 */
		void Initialize(FFrameNumber InCenterTime, FFrameRate InTickResolution, FFrameRate InDisplayRate);

		/**
		 * Refresh the display rate on the data UObject without re-seeding. Use when the focused
		 * MovieScene's display rate changes after Initialize has already run.
		 */
		void SetDisplayRate(FFrameRate InTickResolution, FFrameRate InDisplayRate);

		/** Drop the data UObject. Called from the destructor; harmless to call twice. */
		void Shutdown();

		/** @return the owned data model, or nullptr if Initialize() was not yet called. */
		UTimePosingData* GetData() const { return Data.Get(); }

		/**
		 * Locate the anchor under the supplied local-pixel position, if any.
		 *
		 * @param InMouseLocalX        Mouse local X within the host widget.
		 * @param InMouseLocalY        Mouse local Y within the host widget.
		 * @param InWidgetLocalHeight  Local height of the host widget (vertical hit-area).
		 * @param InFrameToLocalPixelX Maps a frame to local pixel X.
		 * @param InHitHalfWidthPixels Tolerance to either side of an anchor bar.
		 */
		TOptional<EAnchor> HitTest(
			double InMouseLocalX,
			double InMouseLocalY,
			double InWidgetLocalHeight,
			const TFunction<double(FFrameNumber)>& InFrameToLocalPixelX,
			double InHitHalfWidthPixels = 6.0) const;

		/**
		 * Begin dragging the supplied anchor. Opens an undo transaction. Idempotent.
		 *
		 * @param InAnchor             which anchor is being grabbed.
		 * @param InMouseStartFrame    frame the mouse was over at the moment the drag started; later
		 *                             UpdateDrag calls move the anchor by (CurrentFrame - InMouseStartFrame).
		 */
		void BeginDrag(EAnchor InAnchor, FFrameNumber InMouseStartFrame);

		/** Update the active drag with the latest mouse frame. No-op if no drag is active. */
		void UpdateDrag(FFrameNumber InCurrentFrame);

		/** Finalize the drag; closes the transaction. No-op if no drag is active. */
		void EndDrag();

		/** Roll back the in-flight drag if any. Called on tool deactivation / focus loss. */
		void CancelDrag();

		bool IsDragging() const { return ActiveDragAnchor.IsSet(); }
		TOptional<EAnchor> GetDraggingAnchor() const { return ActiveDragAnchor; }

	private:
		/** Owned UObject. TStrongObjectPtr keeps it alive through the GC root set without manual
		 * AddToRoot/RemoveFromRoot bookkeeping; Reset() in Shutdown drops the reference. */
		TStrongObjectPtr<UTimePosingData> Data;

		/** Which anchor is being dragged, if any. */
		TOptional<EAnchor> ActiveDragAnchor;

		/** Snapshot of the dragged anchor's time when the drag began. */
		FFrameNumber DragStartAnchorTime = FFrameNumber(0);

		/**
		 * Snapshot of the OPPOSITE anchor's time when the drag began (FarLeft<->FarRight,
		 * MiddleLeft<->MiddleRight). When Shift is held during UpdateDrag, the opposite anchor is
		 * mirrored to this value minus the drag delta. Kept independent of the live opposite-anchor
		 * time so the mirror math always references the start frame even when Shift is pressed,
		 * released, and re-pressed mid-drag.
		 */
		FFrameNumber DragStartOppositeAnchorTime = FFrameNumber(0);

		/** Snapshot of the frame the mouse was over when the drag began. */
		FFrameNumber DragStartMouseFrame = FFrameNumber(0);

		/** Open transaction for the active drag, if any. */
		TUniquePtr<FScopedTransaction> ActiveTransaction;
	};
}
