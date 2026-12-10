// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"
#include "TimePosing/TimePosingTypes.h"
#include "UObject/Object.h"

#include "TimePosingData.generated.h"

/**
 * Time Posing's view-agnostic data model.
 *
 * Four FFrameNumber anchors describe an additive-weighting range. Keys between
 * MiddleLeft and MiddleRight receive the full delta when the user manipulates a
 * Control Rig control or actor; keys between FarLeft <-> MiddleLeft and
 * MiddleRight <-> FarRight receive a decreasing delta according to the falloff curve
 * configured in UTimePosingSettings. Keys outside FarLeft <-> FarRight receive no delta.
 *
 * Anchors maintain the ordering FarLeft < MiddleLeft <= MiddleRight < FarRight. The two
 * middles are allowed to collapse to the same frame - that just means the full-weight band
 * is a single key and everything else is in falloff. Far anchors are kept strictly outside
 * their inner middle by at least one display frame so the falloff zones have non-zero width.
 */
UCLASS()
class SEQUENCERANIMTOOLS_API UTimePosingData : public UObject
{
	GENERATED_BODY()

public:
	UTimePosingData();

	/** The four anchor times, left to right. */
	UPROPERTY()
	FFrameNumber FarLeft;

	UPROPERTY()
	FFrameNumber MiddleLeft;

	UPROPERTY()
	FFrameNumber MiddleRight;

	UPROPERTY()
	FFrameNumber FarRight;

	/**
	 * Tick count of one display-rate frame, used as both the snap interval (anchor values land
	 * on multiples of this) and the minimum allowed gap between neighboring anchors. The Tool
	 * pushes this in from the Sequencer's TickResolution/DisplayRate on Initialize and whenever
	 * the focused MovieScene's display rate changes. Defaults to 1 so anchors can still move at
	 * sub-display-frame resolution if no rates were ever supplied.
	 */
	void SetTicksPerDisplayFrame(int32 InTicksPerDisplayFrame);
	int32 GetTicksPerDisplayFrame() const { return TicksPerDisplayFrame; }

	/** @return InTime rounded to the nearest multiple of TicksPerDisplayFrame (banker-safe via DivideAndRoundNearest). */
	FFrameNumber SnapToDisplayFrame(FFrameNumber InTime) const;

	/**
	 * Seed the four anchors around InCenter using widths expressed in ticks.
	 *
	 *   MiddleLeft  = InCenter - InCenterHalfWidth
	 *   MiddleRight = InCenter + InCenterHalfWidth
	 *   FarLeft     = MiddleLeft  - InFalloffWidth
	 *   FarRight    = MiddleRight + InFalloffWidth
	 *
	 * After laying out, all four anchors are snapped to display-frame boundaries. The center
	 * half-width is allowed to be zero, which collapses MiddleLeft and MiddleRight onto InCenter
	 * (single-frame full-weight band). The falloff width is floor-clamped to one display frame
	 * so the falloff zones stay non-degenerate. The falloff curve itself is not stored here - it
	 * is read live from UTimePosingSettings whenever a weight is computed.
	 */
	void SeedAroundCenter(FFrameNumber InCenter, FFrameNumber InCenterHalfWidth, FFrameNumber InFalloffWidth);

	/**
	 * Move a single anchor to a new time. The requested time is first snapped to the nearest
	 * display-frame boundary; the resulting position is then validated against the neighbor
	 * invariants.
	 *
	 * Far anchors clamp against their inner middle neighbor with a minimum gap of one display
	 * frame, so the falloff zones never collapse. The two middles can collapse onto each other
	 * (allowed) - the only protection is the strict ordering MiddleLeft <= MiddleRight. The
	 * middles SWAP when the user drags one strictly past the other - e.g. dragging MiddleLeft
	 * from 10 toward 20 while MiddleRight is at 15 ends with MiddleLeft=15 (gets MiddleRight's
	 * old position) and MiddleRight=20 (gets the snapped request).
	 *
	 * One exception: when the two middles are stacked at the same frame (or one display-frame
	 * apart - the visual minimum where they're still indistinguishable), the moved anchor stays
	 * put and only the OTHER middle moves to the snapped request. This is a fat-finger safeguard
	 * for the case where the user can't visually distinguish the two stacked-together middle bars.
	 *
	 * @return the anchor identity that ultimately holds the user's requested position. Equal to
	 *         InAnchor for non-crossing moves; flipped to the opposite middle when a swap (or
	 *         the close-neighbor exception) routes the request through the other anchor. Drag
	 *         controllers use this to keep ActiveDragAnchor in sync with the data.
	 */
	UE::AIE::TimePosing::EAnchor MoveAnchor(UE::AIE::TimePosing::EAnchor InAnchor, FFrameNumber InRequestedTime);

	/**
	 * Set all four anchors, each snapped to a display frame; a far anchor closer than one display frame to its middle moves out to
	 * one display frame. Changes nothing and returns false unless the values keep FarLeft < MiddleLeft <= MiddleRight < FarRight.
	 */
	bool SetAnchors(FFrameNumber InFarLeft, FFrameNumber InMiddleLeft, FFrameNumber InMiddleRight, FFrameNumber InFarRight);

	/** @return the current time of an anchor. */
	FFrameNumber GetAnchorTime(UE::AIE::TimePosing::EAnchor InAnchor) const;

	/**
	 * Compute the weight (0..1) applied to a key at InKeyFrame.
	 *  - 0 outside [FarLeft, FarRight]
	 *  - 1 inside [MiddleLeft, MiddleRight]
	 *  - smooth falloff in the outer two segments
	 *
	 */
	TOptional<double> ComputeWeight(FFrameNumber InKeyFrame) const;

	/**
	 * Given an observed delta InDelta at the supplied time, return the underlying "full delta"
	 * that would be applied at weight 1.0. The user observes the change at the weight returned
	 * by ComputeWeight(InTime); the unweighted source delta is InDelta / weight.
	 *
	 * Returns unset if the supplied time is outside the falloff range (no weight at that time)
	 * or if the weight is non-positive (division would be undefined). Callers should treat the
	 * unset case as "this drag did nothing useful for the range".
	 */
	TOptional<double> ComputeFullDelta(FFrameNumber InTime, double InDelta) const;

	/** @return the falloff weight for InAlpha (0 at the far anchor, 1 at the middle) using the falloff curve from the settings. */
	static double EvaluateFalloff(double InAlpha);

	/**
	 * Link Around Range layout: FarLeft one display frame before InRangeStart, FarRight at the exclusive
	 * InRangeEnd, middles at the stored half-widths around InPivot, clamped one display frame inside the fars.
	 */
	void ApplyRangeLink(FFrameNumber InRangeStart, FFrameNumber InRangeEnd, FFrameNumber InPivot);

	/** Re-derive the Link Around Range half-widths from the current centre width (extra frame goes right). */
	void ResetRangeHalfWidths();

	/**
	 * Link Around Range drag: set the dragged middle's half-width from InRequestedTime (kept on its
	 * side of the pivot and inside the fars), then re-lay out the middles. Far anchors are not moved.
	 * When the middles are stacked and bInAllowStackedRedirect is set, a request across the pivot moves the other middle.
	 * @return the middle that was moved.
	 */
	UE::AIE::TimePosing::EAnchor MoveRangeLinkedMiddle(UE::AIE::TimePosing::EAnchor InAnchor, FFrameNumber InRequestedTime, bool bInAllowStackedRedirect = true);

	/** Ticks from the pivot to MiddleLeft in Link Around Range mode. */
	UPROPERTY()
	FFrameNumber RangeLeftHalfWidth;

	/** Ticks from the pivot to MiddleRight in Link Around Range mode. */
	UPROPERTY()
	FFrameNumber RangeRightHalfWidth;

private:
	/** Place the middles at the half-widths around RangePivot, clamped one display frame inside the fars. */
	void LayoutRangeMiddles();

	/** Current time the Link Around Range middles are laid out around. Set by ApplyRangeLink. */
	FFrameNumber RangePivot;

	/**
	 * Ticks per display-rate frame. Doubles as the snap interval and the minimum neighbor gap.
	 * Transient and view-supplied - not serialized because it's derived from the live Sequencer
	 * focused MovieScene, not authored data. Default of 1 means "no snapping / 1-tick gap" so
	 * pre-Initialize calls behave like the legacy code path.
	 */
	int32 TicksPerDisplayFrame = 1;
};
