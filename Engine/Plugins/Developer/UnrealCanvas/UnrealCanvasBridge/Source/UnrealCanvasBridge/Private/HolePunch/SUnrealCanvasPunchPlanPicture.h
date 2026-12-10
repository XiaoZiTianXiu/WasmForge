// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// What the punch draws for a Transform or Merge preview (the page's
// TransformPreview): the output canvas, the picture placed in it, and the
// editing chrome the page draws over it, which the punch covers. The page
// keeps the gestures: its handles stay under the punch, invisible but hit.
//
// Described by the rect's Plan, the data-*-native-plan attribute on the page
// (src/lib/unreal/punchPlan.ts in the web frontend repo), where every length is a
// fraction of the source or of the canvas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

/** The page's plan, parsed. */
struct FUnrealCanvasPunchPlan
{
	/** Result: the output canvas. Crop: the whole source with its crop box. */
	bool bCropMode = false;
	/** Result: the source region shown, as UVs of the source. Crop: the box, as
	 *  fractions of the surface, which is the source turned and flipped by
	 *  RotateDeg and the flips (the source itself when neither is set). */
	FBox2f Crop = FBox2f(FVector2f(0.0f, 0.0f), FVector2f(1.0f, 1.0f));
	/** Result: the picture's centre and size before rotation, as fractions of the canvas. */
	FVector2f Center = FVector2f(0.5f, 0.5f);
	FVector2f Size = FVector2f(1.0f, 1.0f);
	/** Degrees clockwise about the picture's centre, after the flips. Crop: a
	 *  multiple of 90, the whole source turned to fill the surface. */
	float RotateDeg = 0.0f;
	/** Flips in the picture's own frame, before the rotation. */
	bool bFlipH = false;
	bool bFlipV = false;
	/** Result: "black", "white" or "transparent". Empty under a Merge underlay. */
	FString Background;
	/** Result: the picture's dashed outline. */
	bool bOutline = false;
	/** Merge: the surface's own clip fills the canvas under the picture, which is
	 *  the rect's second file (a clip slot 1 plays, or a still). */
	bool bUnderlay = false;
	/** Merge: the picture's opacity, 0..1. */
	float Opacity = 1.0f;
	/** Merge: how the picture combines with the underlay, a MergeMode value
	 *  ("screen", "multiply", ...). Empty is Over. */
	FString Blend;
	/** Merge: what a second clip shorter than the first does after its last
	 *  frame ("end"): loops, or disappears. Neither holds that frame. */
	bool bLoop = false;
	bool bHideAtEnd = false;
	/** Grip centres, as fractions of the surface. */
	TArray<FVector2f> Grips;

	/** Parses the page's data-*-native-plan attribute; unset for an empty or unreadable one. */
	static TOptional<FUnrealCanvasPunchPlan> Parse(const FString& Json);

	/** Crop mode: the whole source drawn to fill a surface of SurfaceSize, turned
	 *  and flipped as RotateDeg and the flips say. Out: the source's own box,
	 *  centred on the surface, and the transform about that box's centre. */
	void CropPicturePlacement(const FVector2f& SurfaceSize, FVector2f& OutPictureSize, FSlateRenderTransform& OutTransform) const;
};

class SUnrealCanvasPunchPlanPicture : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasPunchPlanPicture)
	{}
		/** The picture. The plan's crop becomes its UV region. */
		SLATE_ATTRIBUTE(const FSlateBrush*, Brush)
		/** Merge: what fills the canvas under the picture. */
		SLATE_ATTRIBUTE(const FSlateBrush*, UnderBrush)
		/** Degrees counterclockwise each brush's texture turns to stand upright
		 *  (UnrealCanvasPunchVideoRotation): 0, 90, 180 or 270. The plan is upright. */
		SLATE_ATTRIBUTE(int32, Rotation)
		SLATE_ATTRIBUTE(int32, UnderRotation)
		/** The caller's plan. Null draws a turned picture fitted upright, as the
		 *  media tier's scale box fits an upright one, and nothing otherwise. */
		SLATE_ATTRIBUTE(const FUnrealCanvasPunchPlan*, Plan)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	/** Lets go of the blend material's instance and the textures it holds, for
	 *  when the Merge preview ends: a collapsed widget does not paint again. */
	void ReleaseBlend();

private:
	TAttribute<const FSlateBrush*> Brush;
	TAttribute<const FSlateBrush*> UnderBrush;
	TAttribute<int32> Rotation;
	TAttribute<int32> UnderRotation;
	TAttribute<const FUnrealCanvasPunchPlan*> Plan;

	/** The transparent background, one tiled box: made on first use. */
	const FSlateBrush& CheckerBrush() const;

	/**
	 * Draws a Merge preview's two layers as one opaque box through the blend
	 * material: the underlay filling the canvas, the picture placed by the plan
	 * and combined with it by the plan's blend mode and opacity. Nothing for
	 * Over or a layer that is not a texture: the caller's layers show.
	 */
	void PaintBlended(FSlateWindowElementList& Out, int32 DrawLayer, const FGeometry& CanvasGeometry, const FUnrealCanvasPunchPlan& P,
		const FSlateBrush& Under, int32 UnderRotationCCW, const FSlateBrush& Picture, int32 PictureRotationCCW,
		const FLinearColor& Tint) const;

	/** The blend material's instance and the brush that draws it, made on first use. */
	mutable TStrongObjectPtr<UMaterialInstanceDynamic> BlendMaterial;
	mutable FSlateBrush BlendBrush;
	mutable TStrongObjectPtr<UTexture2D> CheckerTexture;
	mutable FSlateBrush CheckerTile;
};
