// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SPickerButton.h"

#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"

namespace UE::ControlRigEditor
{
void SPickerButton::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnClicked(InArgs._OnClicked)
		.ContentPadding(0.f)
		.IsFocusable(false)
		[
			SNew(SImage)
			.Image(FAppStyle::GetBrush("Icons.Use"))
			.ColorAndOpacity(FSlateColor::UseForeground())
		]
	];
}
}
