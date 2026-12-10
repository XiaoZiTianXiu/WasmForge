// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Layout/Visibility.h"
#include "Math/Box2D.h"
#include "Math/Vector2D.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

/**
 * A punched surface that leaves out the page's boxes over it (FUnrealCanvasHolePunchRect::Covers). A context menu, a
 * dropdown or chrome floating over the canvas draws on the page, under the punch, so the punch must not draw there.
 * Slate only clips to the inside of a box, so with covers the content paints once per part left uncovered.
 * The pointer is the page's there too: a surface that takes hit tests (a 3D view, for its camera) stops taking them
 * while the cursor is over a cover, so a click on a menu reaches the menu.
 */
class SUnrealCanvasPunchCutout : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasPunchCutout) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		/** The boxes to leave out, in fractions of the surface's size. */
		SLATE_ATTRIBUTE(TArray<FBox2f>, Covers)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	/** Bounds less InCovers, as disjoint boxes that together fill what no cover touches. Empty when the covers hide
	 *  all of it. Parts thinner than half a unit are dropped. */
	static TArray<FBox2f> Uncovered(const FBox2f& Bounds, TConstArrayView<FBox2f> InCovers);

	/** Whether Point, local to a surface of Size, is in one of InCovers (fractions of Size). */
	static bool IsOverCover(const FVector2f& Point, const FVector2f& Size, TConstArrayView<FBox2f> InCovers);

	/** Moves the part of InOutParts that holds Point, if any, to the end. Slate hit-tests a widget only within the clip
	 *  of its last paint, so the part under the cursor paints last and a 3D view takes input across all its parts. */
	static void MovePartAtPointLast(TArray<FBox2f>& InOutParts, const FVector2f& Point);

private:
	/** The visibility the surface was given, without hit tests while the cursor is over a cover. */
	EVisibility GetSurfaceVisibility() const;

	TAttribute<TArray<FBox2f>> Covers;
	TAttribute<EVisibility> SurfaceVisibility;
};
