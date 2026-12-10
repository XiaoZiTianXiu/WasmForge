// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SClassPill.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Layout/SBox.h"
#include "Styling/CoreStyle.h"
#include "Math/RandomStream.h"
#include "Styling/StyleColors.h"

void SClassPill::Construct(const FArguments& InArgs)
{
	if (InArgs._ColorOverride == FColor(0, 0, 0, 0))
	{
		const uint32 Hash = GetTypeHash(InArgs._ClassName);
		const uint8 H = ((Hash >> 0) & 0xFF) ^ ((Hash >> 8) & 0xFF) ^ ((Hash >> 16) & 0xFF) ^ ((Hash >> 24) & 0xFF);
		const uint8 S = 128 + ((Hash >> 8) & 0x7F);
		const uint8 V = 255;
		Color = FLinearColor::MakeFromHSV8(H, S, V).ToFColor(false);
	}
	else
	{
		Color = InArgs._ColorOverride;
	}
	
	DesiredWidth = InArgs._WidthOverride > 0 ? InArgs._WidthOverride : 8.0f;
	DesiredHeight = InArgs._HeightOverride > 0 ? InArgs._HeightOverride : 4.0f;

	ChildSlot
	[
		SNew(SBox)
		.MinDesiredWidth(DesiredWidth)
		.MinDesiredHeight(DesiredHeight)
		.Padding(0.0f)
	];
}

int32 SClassPill::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const 
{
	const float Radius = FMath::Min(AllottedGeometry.GetLocalSize().X, AllottedGeometry.GetLocalSize().Y) * 0.5f;

	// Draw background circle.

	const FSlateRoundedBoxBrush PillBrush(FStyleColors::Foreground, FVector4(Radius, Radius, Radius, Radius), FVector2D(DesiredWidth, DesiredHeight));

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId++,
		AllottedGeometry.ToPaintGeometry(),
		&PillBrush,
		bParentEnabled && IsEnabled() ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect,
		Color
	);

	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled && IsEnabled());
}