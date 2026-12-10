// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SLeafWidget.h"

class SGraphEditor;
class SGraphPanel;
class UTexture2D;

/**
 * The Unreal Canvas canvas backdrop: a flat fill and a dot grid, drawn behind a graph panel and pinned to
 * the graph's own coordinate space so the dots pan and zoom with the nodes.
 *
 * It exists because Unreal Canvas has TWO backdrops, not one -- a canvas surface and a graph surface, in
 * visibly different colours -- and which one a level gets is a fact about the canvas on screen. The
 * Engine's own backdrop is one appearance for every graph editor in the product, so the panel's is
 * switched off (SGraphPanel::SetShouldDrawBackground) and this paints underneath instead.
 *
 * Colours and grid come from the node-kind manifest, never from constants here: the web UI owns
 * them, and a hex re-typed on this side is a hex that drifts. Nothing is painted at all until a
 * surface has been handed in, so a manifest that predates the surfaces block leaves the Engine's
 * backdrop on rather than getting a Unreal Canvas-coloured guess.
 *
 * The dot grid is ONE draw element regardless of zoom -- a tiled brush over a cell-sized texture --
 * because the honest alternative is per-dot elements and at a 0.3 zoom a 1600x900 panel holds a
 * quarter of a million dots. The web has the same problem and answers it the same way (an SVG
 * <pattern> the browser tiles); this is that answer in Slate's vocabulary.
 */
class SUnrealCanvasGraphBackdrop : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasGraphBackdrop) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/**
	 * Point the grid at the panel whose pan and zoom it follows, and say what to paint.
	 *
	 * One call rather than two setters: a surface without a panel would paint a fill anchored to
	 * nothing, and a panel without a surface has no colours to paint with. They arrive together --
	 * both are known at the moment a canvas is shown -- so they are set together.
	 */
	void SetSurface(const TSharedPtr<SGraphEditor>& InGraphEditor, const FUnrealCanvasSurfaceStyle& InStyle, float InDotGap, float InDotRadius);

	/** Stop painting entirely. What the empty state and a manifest with no surfaces both get. */
	void ClearSurface();

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

private:
	/**
	 * Below this many pixels per cell the grid is sub-pixel and reads as a flat wash, so it is
	 * dropped: a two-pixel texture tiled a thousand times costs the same as a useful one and adds
	 * only shimmer while panning. The web's dots fade to nothing at the same scale for the same
	 * reason, so this matches what it draws rather than diverging from it.
	 */
	static constexpr int32 MinCellPixels = 3;

	/** Above this the dots are so far apart they are decoration, and the texture is wasted memory. */
	static constexpr int32 MaxCellPixels = 96;

	/** The panel currently being drawn behind, or null when nothing is mounted. */
	SGraphPanel* ResolvePanel() const;

	/** Cell size in local units at the current zoom, or 0 when there is nothing to draw. */
	int32 CurrentCellPixels() const;

	/**
	 * One cell of the grid, as a texture the size of the cell.
	 *
	 * Size-per-cell rather than one texture scaled, because Slate derives a tiled brush's repeat
	 * count from the TEXTURE's dimensions (ElementBatcher: LocalSize / TextureWidth), so the texture
	 * size IS the cell size -- there is no other knob. Cached per cell size; the zoom table is a
	 * few dozen entries, so the cache is bounded by construction.
	 */
	UTexture2D* GetOrCreateCellTexture(int32 CellPixels) const;

	TWeakPtr<SGraphEditor> GraphEditorWeak;

	FUnrealCanvasSurfaceStyle Style;
	float DotGap = 0.f;
	float DotRadius = 0.f;
	bool bHasSurface = false;

	/** Retinted per paint; the brush itself is white. */
	FSlateBrush DotBrush;

	/** Keyed by cell size in pixels. Strong because a UObject referenced only by a Slate brush has
	 *  nothing keeping it alive, and the first GC would take the grid with it. */
	mutable TMap<int32, TStrongObjectPtr<UTexture2D>> CellTextures;

	/** What DotBrush is currently pointing at, so a paint can tell a ready brush from a stale one. */
	mutable int32 BrushCellPixels = 0;
};
