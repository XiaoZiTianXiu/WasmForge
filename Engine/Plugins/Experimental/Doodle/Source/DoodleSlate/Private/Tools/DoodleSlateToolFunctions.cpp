// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/DoodleSlateToolFunctions.h"
#include "Layout/Geometry.h"
#include "Layout/PaintGeometry.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Styling/SlateBrush.h"
#include "Tools/DoodleSlateToolContext.h"

namespace UE::Doodle
{

int32 PaintBrushCursor(const FSlateToolPaintArgs& InArgs, TOptional<float> InSize, TOptional<FLinearColor> InFillColor)
{
	if (!InArgs.CursorPosition.IsSet())
	{
		return InArgs.LayerId;
	}

	const FBrushStyle BrushStyle = InArgs.Canvas.GetBrushStyle();

	// Convert brush size from view box space to viewport space
	const FVector2f Radius = FVector2f(FMath::Abs(InArgs.ViewTransform.TransformScalar(InSize.Get(BrushStyle.Size) * 0.5f)));
	if (FMath::IsNearlyZero(Radius.X))
	{
		return InArgs.LayerId;
	}

	FLinearColor BorderColor = FLinearColor::White;
	FLinearColor FillColor = BrushStyle.Color;
	FillColor.A = 1.f;

	if (InFillColor.IsSet())
	{
		FillColor = *InFillColor;
	}

	const bool bLightColor = FillColor.GetLuminance() > 0.5f;
	if (bLightColor)
	{
		BorderColor = FLinearColor(0.25f, 0.25f, 0.25f);
	}

	FSlateBrush CircleBrush;
	CircleBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	CircleBrush.TintColor = FLinearColor::Transparent;
	CircleBrush.OutlineSettings.Color = BorderColor;
	CircleBrush.OutlineSettings.Width = 2.f;
	CircleBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;

	FSlateDrawElement::MakeBox(InArgs.DrawElements
		, InArgs.LayerId
		, InArgs.AllottedGeometry.ToPaintGeometry(2.f * Radius, FSlateLayoutTransform(1.f, *InArgs.CursorPosition - Radius))
		, &CircleBrush
		, ESlateDrawEffect::None
		, FillColor);

	return InArgs.LayerId;
}


} // UE::Doodle
