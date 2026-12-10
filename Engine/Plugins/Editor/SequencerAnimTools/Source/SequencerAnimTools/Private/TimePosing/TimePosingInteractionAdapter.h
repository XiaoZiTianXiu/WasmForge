// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/DelayedDrag.h"
#include "Misc/FrameNumber.h"
#include "TimePosing/TimePosingTypes.h"

class FSlateWindowElementList;
class FTimePosingTool;
class SWidget;
struct FFocusEvent;
struct FGeometry;
struct FPointerEvent;

namespace UE::AIE::TimePosing
{
	class FTimePosingTool;

	/**
	 * View-agnostic dispatcher shared by FCurveEditorTimePosingToolExtension and
	 * STimePosingSequencerOverlay (and the future SimpleView tool).
	 *
	 * Holds the per-host mouse-down state (FDelayedDrag + which anchor was hit) and the scrub
	 * flag. The actual data + drag state lives on the FTimePosingTool, which the host resolves
	 * and passes in. Frame<->pixel conversion is also host-specific so the host passes callables.
	 *
	 * Hosting this by value gives each adapter its own delayed-drag bookkeeping while the
	 * underlying anchor / drag-target state stays shared on the FTimePosingTool.
	 */
	class FTimePosingInteractionAdapter
	{
	public:
		FTimePosingInteractionAdapter() = default;

		/** Paint the falloff gradients + full-weight band (TimePosingRendering::PaintBand) at InLayerId. No-op with a null tool. */
		void PaintBand(
			const FGeometry& InGeometry,
			FSlateWindowElementList& OutDrawElements,
			int32 InLayerId,
			ESlateDrawEffect InDrawEffects,
			const TFunction<double(FFrameNumber)>& InFrameToLocalPixelX,
			const FTimePosingTool* InTool) const;

		/** Paint the four anchor bars (TimePosingRendering::PaintAnchors) at InLayerId. No-op with a null tool. */
		void PaintAnchors(
			const FGeometry& InGeometry,
			FSlateWindowElementList& OutDrawElements,
			int32 InLayerId,
			ESlateDrawEffect InDrawEffects,
			const TFunction<double(FFrameNumber)>& InFrameToLocalPixelX,
			const FTimePosingTool* InTool) const;

		FReply OnMouseButtonDown(
			SWidget& InOwningWidget,
			const FGeometry& InGeometry,
			const FPointerEvent& InMouseEvent,
			const TFunction<double(FFrameNumber)>& InFrameToLocalPixelX,
			FTimePosingTool* InTool);

		FReply OnMouseMove(
			SWidget& InOwningWidget,
			const FGeometry& InGeometry,
			const FPointerEvent& InMouseEvent,
			const TFunction<FFrameNumber(double)>& InLocalPixelXToFrame,
			FTimePosingTool* InTool);

		FReply OnMouseButtonUp(
			SWidget& InOwningWidget,
			const FGeometry& InGeometry,
			const FPointerEvent& InMouseEvent,
			FTimePosingTool* InTool);

		void OnFocusLost(const FFocusEvent& InFocusEvent, FTimePosingTool* InTool);

		void SetScrubbing(bool bInScrubbing) { bScrubbing = bInScrubbing; }
		bool IsScrubbing() const { return bScrubbing; }

		/** Clear pending mouse state. Called when the host detaches (e.g. curve editor deactivates). */
		void Reset();

	private:
		struct FMouseDownState
		{
			FDelayedDrag DelayedDrag;
			EAnchor PendingAnchor;

			FMouseDownState(const FVector2D& InLocalMousePos, FKey InEffectingButton, EAnchor InAnchor)
				: DelayedDrag(InLocalMousePos, InEffectingButton)
				, PendingAnchor(InAnchor)
			{}
		};

		TOptional<FMouseDownState> MouseDownOp;
		bool bScrubbing = false;
	};
}
