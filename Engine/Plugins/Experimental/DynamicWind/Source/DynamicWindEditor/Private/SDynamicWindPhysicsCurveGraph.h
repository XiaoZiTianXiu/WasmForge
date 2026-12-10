// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

/**
 * Plots one or more curves of a resolved physics quantity against chain length. The owner supplies sampled
 * points; this widget only scales and draws them, and marks the length of the bone being inspected.
 */
class SDynamicWindPhysicsCurveGraph : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDynamicWindPhysicsCurveGraph) {}
	SLATE_END_ARGS()

	/** One labelled polyline in graph space, where X is metres and Y is the plotted quantity. */
	struct FCurve
	{
		TArray<FVector2f> Points;
		FLinearColor      Color = FLinearColor::White;
		FText             Label;
	};

	void Construct(const FArguments& InArgs);

	/**
	 * Replaces the plotted data. MarkerLength draws a vertical rule at the inspected bone's chain length,
	 * and is ignored when negative. The Y axis is scaled to the supplied points.
	 */
	void SetCurves(TArray<FCurve> InCurves, float MarkerLength, const FText& InYAxisLabel);

	virtual int32 OnPaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	/** Maps a point in graph space to widget-local pixels. */
	FVector2D ToLocal(const FVector2f& GraphPoint, const FVector2D& LocalSize) const;

	TArray<FCurve> Curves;

	float MarkerLength = -1.0f;

	FVector2f XRange = FVector2f(0.0f, 1.0f);
	FVector2f YRange = FVector2f(0.0f, 1.0f);

	FText YAxisLabel;
};
