// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SImCheckBox.h"

#include "Widgets/Text/STextBlock.h"

SLATE_IMPLEMENT_WIDGET(SImCheckBox)

void SImCheckBox::PrivateRegisterAttributes(FSlateAttributeInitializer& AttributeInitializer)
{
}

void SImCheckBox::Construct(const FArguments& InArgs)
{
	TextBox = SNew(STextBlock).Visibility(EVisibility::HitTestInvisible);
	SCheckBox::Construct(
		SCheckBox::FArguments()
		.IsChecked(InArgs._IsChecked)
		.OnCheckStateChanged(InArgs._OnCheckStateChanged)
		[
			TextBox.ToSharedRef()
		]
	);
}

void SImCheckBox::SetText(const FText& InText)
{
	TextBox->SetText(InText);
}
