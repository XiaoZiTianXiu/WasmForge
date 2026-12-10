// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Layout/Children.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "Widgets/SPanel.h"

/**
 * Two previews of the same size, one seam, one shared view.
 *
 * The web UI's compare, in the shape Slate wants it. Both sides are arranged at the FULL size of this
 * panel, and the right-hand one is painted over the left up to a draggable seam -- rather than the two
 * being packed into half-width panes. That is the whole difference between a comparison and a pair of
 * thumbnails: half-width panes would letterbox each result differently, so the same pixel of the same
 * subject would sit at two different screen positions and the eye would have to do the alignment the
 * widget exists to do.
 *
 * **Deliberate deviation from the web, recorded here because it looks like a bug otherwise.** The web
 * anchors its seam to the *content* (`clipPath` inside the shared zoom transform, divider mapped back
 * out through the scale -- `VideoComparisonWiper.tsx`), so the seam pans with the picture. This seam is
 * in **screen space**: it stays where the user put it while the picture moves underneath. Two reasons,
 * and the second is the load-bearing one. It is schema-agnostic -- the web's trick needs to know the
 * transform, which for an orbiting mesh is not a translation at all -- and the alignment guarantee that
 * makes a content seam worth having is preserved anyway, because both sides share one view state (see
 * below) rather than two that happen to match.
 *
 * **The second side is display-only, on purpose.** It is wrapped hit-test-invisible, so every gesture
 * lands on side A, and whatever A reports through `IUnrealCanvasNavigablePreview` is pushed into B. That is
 * the same contract the maximized view uses to carry a camera across a version step, used
 * one level sideways: the host does not know whether it is moving a zoom, a pan or an orbit, and a
 * viewer that does not recognise the schema declines and keeps its own framing. Giving each side its
 * own gestures would mean two view states to keep equal, and "equal until someone drags the wrong
 * half" is exactly the failure a compare cannot have.
 *
 * Nothing in here knows what a result is. It takes two widgets and their navigation faces, which is why
 * an image/image, video/video, mesh/mesh or image/video compare all work with no code per pairing.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasCompareWiper : public SPanel
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasCompareWiper)
		: _Wipe(0.5f)
		{
			_Clipping = EWidgetClipping::ClipToBounds;
		}

		/** Shown left of the seam. The side that owns the mouse. */
		SLATE_ARGUMENT(TSharedPtr<SWidget>, LeftContent)

		/** Shown right of the seam. Wrapped hit-test-invisible -- see the class comment. */
		SLATE_ARGUMENT(TSharedPtr<SWidget>, RightContent)

		/** Left's navigation face, when it has one. The driver. */
		SLATE_ARGUMENT(TSharedPtr<IUnrealCanvasNavigablePreview>, LeftNavigation)

		/** Right's navigation face, when it has one. The follower; declines anything it does not speak. */
		SLATE_ARGUMENT(TSharedPtr<IUnrealCanvasNavigablePreview>, RightNavigation)

		/** Left's transport face, when it has a playhead. Same driver/follower split as navigation, on
		 *  the other axis: see FUnrealCanvasPlaybackTransport for why time is its own question. */
		SLATE_ARGUMENT(TSharedPtr<IUnrealCanvasPlayablePreview>, LeftPlayback)

		SLATE_ARGUMENT(TSharedPtr<IUnrealCanvasPlayablePreview>, RightPlayback)

		/** Where the seam starts, as a fraction of the width. */
		SLATE_ARGUMENT(float, Wipe)

	SLATE_END_ARGS()

	SUnrealCanvasCompareWiper();

	void Construct(const FArguments& InArgs);

	/** Seam position as a fraction of the panel's width, for the debug channel. */
	float GetWipe() const { return Wipe; }

	/**
	 * Whether the two sides actually share a view, rather than merely sitting side by side.
	 *
	 * Both faces must exist for anything to be pushed; whether the follower *accepts* what it is sent is
	 * its own decision and is visible on screen, so this reports the part that is not.
	 */
	bool IsLinked() const { return LeftNavigation.IsValid() && RightNavigation.IsValid(); }

	/**
	 * What each side is actually showing, asked of the viewers rather than of this widget's own record
	 * of what it pushed.
	 *
	 * `IsLinked` says the wire exists; these say the signal arrived. A follower that speaks a different
	 * schema declines every push and keeps its own view, which on screen is two pictures at two zooms
	 * with a line between them -- a comparison that has quietly stopped comparing. Asking the follower
	 * is the only way to tell that from a working one, because the pushed copy would agree with itself.
	 */
	FUnrealCanvasNavigationState GetLeaderNavigation() const
	{
		return LeftNavigation.IsValid() ? LeftNavigation->SaveNavigation() : FUnrealCanvasNavigationState();
	}

	FUnrealCanvasNavigationState GetFollowerNavigation() const
	{
		return RightNavigation.IsValid() ? RightNavigation->SaveNavigation() : FUnrealCanvasNavigationState();
	}

	/** Whether the two sides share a playhead. Separate from `IsLinked` because a pairing can have one
	 *  and not the other: two videos sync their time and share no view, two stills the reverse. */
	bool IsPlaybackLinked() const { return LeftPlayback.IsValid() && RightPlayback.IsValid(); }

	/** Each side's own account of where it is in its clip -- asked of the viewers, for the same reason
	 *  the navigation readouts are. A wiper reporting what it pushed would agree with itself. */
	FUnrealCanvasPlaybackTransport GetLeaderTransport() const
	{
		return LeftPlayback.IsValid() ? LeftPlayback->GetTransport() : FUnrealCanvasPlaybackTransport();
	}

	FUnrealCanvasPlaybackTransport GetFollowerTransport() const
	{
		return RightPlayback.IsValid() ? RightPlayback->GetTransport() : FUnrealCanvasPlaybackTransport();
	}

	//~ Begin SWidget interface
	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual FChildren* GetChildren() override;

	virtual int32 OnPaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;
	//~ End SWidget interface

private:
	/** Whether a screen point is on the seam's band or on its handle: where a press starts a wipe. */
	bool IsOnSeam(const FGeometry& Geometry, const FVector2f& ScreenPosition) const;

	/** Move the seam to a local X, clamped so neither side can be wiped away entirely -- a seam at 0 is
	 *  indistinguishable from a compare that failed to load its other half. */
	void SetWipeFromLocalX(float LocalX, const FGeometry& Geometry);

	/**
	 * Push A's view onto B, when it changed.
	 *
	 * Compared before pushing, and that is not micro-optimisation: `RestoreNavigation` on a 3D preview
	 * moves a viewport camera, which invalidates it, so pushing unconditionally every tick would keep an
	 * idle editor redrawing two viewports forever. The comparison is on the serialised payload because
	 * the payload is the contract -- this class cannot read its fields and must not learn to.
	 */
	void SyncFollower();

	/**
	 * Push A's playhead and play state onto B, every tick.
	 *
	 * Unconditional, unlike `SyncFollower` -- and the asymmetry is the point rather than an oversight. A
	 * view changes only when the user does something, so pushing it needs an edge to trigger on. A
	 * playhead changes because time passes, so there is no edge and nothing to compare against: the
	 * change detection lives in the follower, which knows what a frame is worth and can decide that a
	 * few milliseconds of drift are not worth flushing a decoder for.
	 */
	void SyncFollowerPlayback();

	/** The four children, in paint order: left, right, seam, handle. Slotless -- placement is a rule, not
	 *  per-child data. */
	TSlotlessChildren<SWidget> Children;

	float Wipe = 0.5f;

	TSharedPtr<IUnrealCanvasNavigablePreview> LeftNavigation;
	TSharedPtr<IUnrealCanvasNavigablePreview> RightNavigation;

	TSharedPtr<IUnrealCanvasPlayablePreview> LeftPlayback;
	TSharedPtr<IUnrealCanvasPlayablePreview> RightPlayback;

	/** What was last pushed into the follower, serialised. Empty means nothing yet. */
	FString LastPushed;

	bool bDragging = false;
};
