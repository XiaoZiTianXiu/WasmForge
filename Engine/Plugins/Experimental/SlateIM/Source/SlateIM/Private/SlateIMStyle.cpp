// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateIMStyle.h"

#include "Styling/AppStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"

FSlateIMStyle::FSlateIMStyle()
	: FSlateStyleSet(TEXT("SlateIM"))
{
	const FName ButtonStyleName = "WindowMenuBar.Button";

	FButtonStyle MenuButtonStyle = FAppStyle::GetWidgetStyle<FButtonStyle>(ButtonStyleName);
	MenuButtonStyle.NormalPadding.Left = 6.f;
	MenuButtonStyle.NormalPadding.Right = 6.f;
	MenuButtonStyle.PressedPadding.Left = 6.f;
	MenuButtonStyle.PressedPadding.Right = 6.f;

	Set("SlateIM.MenuButton", MenuButtonStyle);

	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FSlateIMStyle::~FSlateIMStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}
