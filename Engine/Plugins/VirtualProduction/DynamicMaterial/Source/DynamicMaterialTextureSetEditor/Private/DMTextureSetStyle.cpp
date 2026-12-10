// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMTextureSetStyle.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateImageBrush.h"
#include "Styling/StyleColors.h"

const ISlateStyle& FDMTextureSetStyle::Get()
{
	static FDMTextureSetStyle Instance;
	return Instance;
}

FDMTextureSetStyle::FDMTextureSetStyle()
	: FSlateStyleSet(TEXT("DMTextureSetStyle"))
{
	Set("TextureSetConfig.Window.Background", new FSlateColorBrush(
		FStyleColors::Panel.GetSpecifiedColor()));

	Set("TextureSetConfig.Cell.Background", new FSlateRoundedBoxBrush(
		FStyleColors::Recessed.GetSpecifiedColor(), 6.0f,
		FStyleColors::Header.GetSpecifiedColor(), 2.0f));

	Set("TextureSetConfig.TextureNameHighlight.Background", new FSlateColorBrush(FStyleColors::Black.GetSpecifiedColor() * FLinearColor(1.f, 1.f, 1.f, 0.5f)));

	Set("TextureSetConfig.TextureNameHighlight.Color", FStyleColors::AccentWhite);
}
