// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDynamicWindPhysicsCurveGraph.h"

#include "Fonts/SlateFontInfo.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "DynamicWindPhysicsCurveGraph"

namespace DynamicWindCurveGraph
{
	static constexpr float MarginLeft   = 34.0f;
	static constexpr float MarginRight  = 6.0f;
	static constexpr float MarginTop    = 6.0f;
	static constexpr float MarginBottom = 16.0f;

	static constexpr int32 GridDivisions = 4;

	static const FLinearColor BackgroundColor(0.02f, 0.02f, 0.02f, 1.0f);
	static const FLinearColor GridColor(0.18f, 0.18f, 0.18f, 1.0f);
	static const FLinearColor AxisTextColor(0.65f, 0.65f, 0.65f, 1.0f);
	// Magenta reads clearly against the blue and yellow curves without being mistaken for one.
	static const FLinearColor MarkerColor(1.00f, 0.10f, 0.90f, 1.0f);

	static FSlateFontInfo AxisFont()
	{
		return FCoreStyle::GetDefaultFontStyle("Regular", 7);
	}

	static FString FormatAxisValue(float Value)
	{
		return (FMath::Abs(Value) >= 10.0f)
			? FString::Printf(TEXT("%.0f"), Value)
			: FString::Printf(TEXT("%.2f"), Value);
	}
}

void SDynamicWindPhysicsCurveGraph::Construct(const FArguments& InArgs)
{
	SetCanTick(false);
}

void SDynamicWindPhysicsCurveGraph::SetCurves(TArray<FCurve> InCurves, float InMarkerLength, const FText& InYAxisLabel)
{
	Curves = MoveTemp(InCurves);
	MarkerLength = InMarkerLength;
	YAxisLabel = InYAxisLabel;

	XRange = FVector2f(TNumericLimits<float>::Max(), TNumericLimits<float>::Lowest());
	YRange = FVector2f(TNumericLimits<float>::Max(), TNumericLimits<float>::Lowest());

	for (const FCurve& Curve : Curves)
	{
		for (const FVector2f& Point : Curve.Points)
		{
			XRange.X = FMath::Min(XRange.X, Point.X);
			XRange.Y = FMath::Max(XRange.Y, Point.X);
			YRange.X = FMath::Min(YRange.X, Point.Y);
			YRange.Y = FMath::Max(YRange.Y, Point.Y);
		}
	}

	if (XRange.X > XRange.Y)
	{
		XRange = FVector2f(0.0f, 1.0f);
		YRange = FVector2f(0.0f, 1.0f);
	}

	// Pad the value axis so a flat curve is not drawn on the frame, and start from zero when the values are
	// all positive so relative magnitude reads correctly.
	YRange.X = FMath::Min(YRange.X, 0.0f);
	if (FMath::IsNearlyEqual(YRange.X, YRange.Y))
	{
		YRange.Y = YRange.X + 1.0f;
	}
	YRange.Y += (YRange.Y - YRange.X) * 0.05f;

	Invalidate(EInvalidateWidgetReason::Paint);
}

FVector2D SDynamicWindPhysicsCurveGraph::ToLocal(const FVector2f& GraphPoint, const FVector2D& LocalSize) const
{
	using namespace DynamicWindCurveGraph;

	const float PlotWidth  = FMath::Max(float(LocalSize.X) - MarginLeft - MarginRight, 1.0f);
	const float PlotHeight = FMath::Max(float(LocalSize.Y) - MarginTop - MarginBottom, 1.0f);

	const float TX = (GraphPoint.X - XRange.X) / FMath::Max(XRange.Y - XRange.X, UE_SMALL_NUMBER);
	const float TY = (GraphPoint.Y - YRange.X) / FMath::Max(YRange.Y - YRange.X, UE_SMALL_NUMBER);

	return FVector2D(
		MarginLeft + TX * PlotWidth,
		MarginTop + (1.0f - TY) * PlotHeight);
}

int32 SDynamicWindPhysicsCurveGraph::OnPaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	using namespace DynamicWindCurveGraph;

	const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
	const FPaintGeometry PaintGeometry = AllottedGeometry.ToPaintGeometry();
	const FSlateFontInfo Font = AxisFont();

	FSlateDrawElement::MakeBox(
		OutDrawElements, LayerId, PaintGeometry,
		FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, BackgroundColor);

	++LayerId;

	// Grid and axis ticks.
	for (int32 Division = 0; Division <= GridDivisions; ++Division)
	{
		const float Alpha = float(Division) / float(GridDivisions);

		const float ValueY = FMath::Lerp(YRange.X, YRange.Y, Alpha);
		const FVector2D RowLeft  = ToLocal(FVector2f(XRange.X, ValueY), LocalSize);
		const FVector2D RowRight = ToLocal(FVector2f(XRange.Y, ValueY), LocalSize);
		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId, PaintGeometry, { RowLeft, RowRight },
			ESlateDrawEffect::None, GridColor, false, 1.0f);

		FSlateDrawElement::MakeText(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(MarginLeft, 12.0f), FSlateLayoutTransform(FVector2f(2.0f, float(RowLeft.Y) - 5.0f))),
			FormatAxisValue(ValueY), Font, ESlateDrawEffect::None, AxisTextColor);

		const float ValueX = FMath::Lerp(XRange.X, XRange.Y, Alpha);
		const FVector2D ColTop    = ToLocal(FVector2f(ValueX, YRange.Y), LocalSize);
		const FVector2D ColBottom = ToLocal(FVector2f(ValueX, YRange.X), LocalSize);
		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId, PaintGeometry, { ColTop, ColBottom },
			ESlateDrawEffect::None, GridColor, false, 1.0f);

		FSlateDrawElement::MakeText(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(30.0f, 12.0f), FSlateLayoutTransform(FVector2f(float(ColBottom.X) - 8.0f, float(LocalSize.Y) - MarginBottom + 2.0f))),
			FormatAxisValue(ValueX), Font, ESlateDrawEffect::None, AxisTextColor);
	}

	++LayerId;

	if (MarkerLength >= XRange.X && MarkerLength <= XRange.Y)
	{
		const FVector2D MarkerTop    = ToLocal(FVector2f(MarkerLength, YRange.Y), LocalSize);
		const FVector2D MarkerBottom = ToLocal(FVector2f(MarkerLength, YRange.X), LocalSize);
		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId, PaintGeometry, { MarkerTop, MarkerBottom },
			ESlateDrawEffect::None, MarkerColor, true, 1.5f);
	}

	++LayerId;

	for (const FCurve& Curve : Curves)
	{
		if (Curve.Points.Num() < 2)
		{
			continue;
		}

		TArray<FVector2D> LocalPoints;
		LocalPoints.Reserve(Curve.Points.Num());
		for (const FVector2f& Point : Curve.Points)
		{
			LocalPoints.Add(ToLocal(Point, LocalSize));
		}

		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId, PaintGeometry, LocalPoints,
			ESlateDrawEffect::None, Curve.Color, true, 1.5f);
	}

	++LayerId;

	// Legend, stacked at the top of the plot area.
	float LegendY = MarginTop + 1.0f;
	for (const FCurve& Curve : Curves)
	{
		if (Curve.Label.IsEmpty())
		{
			continue;
		}

		FSlateDrawElement::MakeText(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(120.0f, 12.0f), FSlateLayoutTransform(FVector2f(MarginLeft + 4.0f, LegendY))),
			Curve.Label, Font, ESlateDrawEffect::None, Curve.Color);

		LegendY += 10.0f;
	}

	if (!YAxisLabel.IsEmpty())
	{
		FSlateDrawElement::MakeText(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(160.0f, 12.0f), FSlateLayoutTransform(FVector2f(MarginLeft + 4.0f, float(LocalSize.Y) - MarginBottom - 11.0f))),
			YAxisLabel, Font, ESlateDrawEffect::None, AxisTextColor);
	}

	return LayerId;
}

FVector2D SDynamicWindPhysicsCurveGraph::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D(280.0f, 150.0f);
}

#undef LOCTEXT_NAMESPACE
