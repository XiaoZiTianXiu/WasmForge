// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AIAssistantFadingThrobber.h"

#include "Rendering/DrawElements.h"


void SAIAssistantFadingThrobber::Construct(const FArguments& InArgs)
{
	PieceImage = InArgs._PieceImage;
	NumPieces = FMath::Max(1, InArgs._NumPieces);
	Radius = InArgs._Radius;
	MinOpacity = InArgs._MinOpacity;

	// Looping curve bound to this widget. By default Play registers an active timer - a
	// repeating tick that keeps Slate drawing frames while we animate, instead of letting
	// it idle. ComputeVolatility below is what redraws us in each of those frames.
	Curve = Sequence.AddCurve(0.0f, FMath::Max(InArgs._Period, 0.01f));
	Sequence.Play(AsShared(), /* bPlayLooped */ true);
}


FVector2D SAIAssistantFadingThrobber::ComputeDesiredSize(float) const
{
	return FVector2D(Radius, Radius) * 2.0;
}


bool SAIAssistantFadingThrobber::ComputeVolatility() const
{
	// Slate has no way to know the curve moved, so without this it would draw the ring
	// once and show that same frame forever.
	return SLeafWidget::ComputeVolatility() || Sequence.IsPlaying();
}


int32 SAIAssistantFadingThrobber::OnPaint(
	const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	// Same ring placement as SCircularThrobber: the offset doubles as the ring radius.
	const FVector2D LocalOffset = (AllottedGeometry.GetLocalSize() - PieceImage->ImageSize) * 0.5f;
	const float DeltaAngle = 2.0f * PI / NumPieces;
	const float Phase = Curve.GetLerp();
	const FLinearColor Tint =
		InWidgetStyle.GetColorAndOpacityTint() * PieceImage->GetTint(InWidgetStyle);

	for (int32 PieceIdx = 0; PieceIdx < NumPieces; ++PieceIdx)
	{
		const float Angle = DeltaAngle * PieceIdx;

		// Every dot runs the same fade, staggered by its position, so the bright spot
		// travels around the ring.
		const float Progress = FMath::Frac(Phase - (float)PieceIdx / (float)NumPieces);

		FLinearColor PieceColor = Tint;
		PieceColor.A *= FMath::Lerp(1.0f, MinOpacity, Progress);

		const FSlateLayoutTransform PieceTransform(
			1.0f, LocalOffset + LocalOffset * FVector2D(FMath::Sin(Angle), FMath::Cos(Angle)));

		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(PieceImage->ImageSize, PieceTransform),
			PieceImage, ESlateDrawEffect::None, PieceColor);
	}

	return LayerId;
}
