// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDisplayClusterConfiguratorLayeringBox.h"

#include "Rendering/DrawElements.h"

void SDisplayClusterConfiguratorLayeringBox::Construct(const FArguments& InArgs)
{
	LayerOffset = InArgs._LayerOffset;
	ShadowBrush = InArgs._ShadowBrush;
	ShadowSize = InArgs._ShadowSize;

	SBox::Construct(SBox::FArguments().Content()[InArgs._Content.Widget]);
}

int32 SDisplayClusterConfiguratorLayeringBox::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 ContentLayerId = LayerId + LayerOffset.Get(0);

	const FSlateBrush* ShadowResource = ShadowBrush.Get();
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		ContentLayerId,
		AllottedGeometry.ToInflatedPaintGeometry(ShadowSize),
		ShadowResource,
		ESlateDrawEffect::None,
		FLinearColor(1.0f, 1.0f, 1.0f, 1.0f)
	);

	return SBox::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, ContentLayerId, InWidgetStyle, bParentEnabled);
}