// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Layout/Children.h"
#include "UnrealCanvasFaceLayout.h"
#include "Widgets/SPanel.h"

/**
 * Arranges a workflow face's tiles at the rectangles FUnrealCanvasFace solves for the space it is given.
 *
 * A face is a flex tree, and Slate's box panels can express *almost* those rules -- which is the
 * problem. Building the arrangement out of nested SHorizontalBox/SVerticalBox slots means writing the
 * fixed/fill/weight arithmetic a second time, in a second vocabulary (FStretch, MinSize, per-axis
 * SBox overrides), and the two copies agreed on every face on this machine except the ones that
 * matter: an OVER-CONSTRAINED face, whose fixed tiles need more room than the body they are drawn
 * into. CSS lets the fill siblings collapse to nothing there; a box panel floors every slot at its
 * content's desired size, so a leaf the web renders at 0px came out 39px tall and shoved 513px of
 * tiles through a 386px body. Arranging from the solver's own rects deletes that whole class of
 * divergence rather than patching this instance of it -- there is now one implementation of the
 * layout rules, it is the one the corpus gate compares against the web UI, and it is headless.
 *
 * Solving in OnArrangeChildren rather than once at construction is what keeps the face live: the
 * panel reflows to whatever the node body actually hands it, on every resize, with no rebuild. It
 * also fixes a subtler error -- the face used to be solved against the NODE's size, which is the body
 * plus the title bar, so every face was laid out for a box slightly taller than the one it got.
 *
 * Lives HERE, in the shared viewers module, rather than in either editor: two hosts now draw faces --
 * the Slate graph editor's node body and the Canvas container's characteristic view -- and the whole
 * argument above is that a face has exactly one arrangement. A second copy of this panel would be the
 * same divergence the panel exists to delete, one level up. It knows nothing about either host: it
 * takes a solved face and a bag of widgets, which is all it has ever taken.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasFacePanel : public SPanel
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasFacePanel)
		{
			// The panel is a placer, not a surface: clicks in the gaps between tiles belong to the node
			// underneath, so it can still be dragged by a bare patch of its own face.
			_Visibility = EVisibility::SelfHitTestInvisible;

			// An over-constrained face genuinely does not fit -- its fixed tiles keep their authored
			// pixels and the total runs past the body. Clipping keeps that inside the node rather than
			// letting a tile paint over the node's border and its pins.
			_Clipping = EWidgetClipping::ClipToBounds;
		}

		/** Gap between siblings, and the face's inset from the body edge. Passed to the solver, which
		 *  applies both, so this widget wants the WHOLE body -- no padding around it. */
		SLATE_ARGUMENT(float, Gap)

	SLATE_END_ARGS()

	SUnrealCanvasFacePanel();

	void Construct(const FArguments& InArgs, const FUnrealCanvasFace& InFace);

	/** Adds one leaf's content, keyed by FUnrealCanvasFaceTileRef::Key() -- how the solver names its rects.
	 *  A key the solver does not report arranges at zero rather than being dropped, so a layout/content
	 *  mismatch shows up as an empty slot instead of as a silently reflowed face. */
	void AddLeaf(const FString& Key, const TSharedRef<SWidget>& Content);

	/**
	 * Adds a widget over the Nth seam between siblings -- a designer's resize grip.
	 *
	 * Dividers are part of the arrangement this panel already solves, so a grip is placed by the same
	 * walk that placed the tiles rather than by a second pass that has to agree with it. The runtime
	 * face adds none and is unchanged; nothing here knows a designer exists.
	 *
	 * `Inflate` widens the grip's hit area beyond the seam on the split's axis (a gap is 8px, and a
	 * grip you have to hit within 8px is a grip you miss).
	 */
	void AddDivider(int32 DividerIndex, const TSharedRef<SWidget>& Content, float Inflate = 0.f);

	void ClearLeaves();

	/**
	 * Swaps in a face whose leaves and seams are the SAME, only weighted differently -- a divider drag,
	 * and nothing else.
	 *
	 * The children stay exactly as they are, which is the point: rebuilding them mid-drag would destroy
	 * the grip that is holding mouse capture, and the drag would end on its first pixel. It also makes
	 * the live preview cost a reflow rather than a teardown, which is what lets a hundred mouse-moves
	 * collapse into one undo step.
	 *
	 * Deliberately NOT a general setter. A face with different leaves needs different children, and
	 * handing one to this would arrange the old widgets at keys the solver no longer reports -- they
	 * would go to zero size and the new tiles would never appear. Call ClearLeaves and rebuild for that.
	 */
	void SetFace(const FUnrealCanvasFace& InFace);

	/** The arrangement for a panel of this local size -- what the designer hit-tests drops against, so
	 *  that the geometry it reasons about is the geometry on screen and not a second solve. */
	FUnrealCanvasFaceArrangement Arrange(FVector2f LocalSize) const;

	//~ Begin SWidget interface
	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual FChildren* GetChildren() override;
	//~ End SWidget interface

private:
	/** The solved arrangement for a panel of this local size. Memoised because OnArrangeChildren runs
	 *  several times a frame per face (paint, hit-test, tick) and each solve walks the whole tree. */
	const FUnrealCanvasFaceArrangement& SolveFor(FVector2f LocalSize) const;

	/** How a child is placed: at a leaf's rect, or over a seam. Slotless children carry no slot data, so
	 *  the placement rule rides here in a parallel array -- see LeafKeys. */
	struct FPlacement
	{
		/** Leaf key, empty for a divider. */
		FString Key;

		/** Divider ordinal, INDEX_NONE for a leaf. */
		int32 DividerIndex = INDEX_NONE;

		float Inflate = 0.f;
	};

	FUnrealCanvasFace Face;
	float Gap = 0.f;

	TSlotlessChildren<SWidget> Children;

	/** Parallel to Children. Slotless children keep this panel free of the slot-attribute machinery it
	 *  has no use for: nothing about a leaf is authored per-slot, it all comes out of the document. */
	TArray<FPlacement> Placements;

	mutable FVector2f SolvedFor = FVector2f(-1.f, -1.f);
	mutable FUnrealCanvasFaceArrangement Solved;
};
