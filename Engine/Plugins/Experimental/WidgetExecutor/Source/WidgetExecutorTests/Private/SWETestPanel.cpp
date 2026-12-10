// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SWETestPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SWETestPanel::Construct(const FArguments& InArgs)
{
	ComboOptions.Add(MakeShared<FString>(TEXT("Alpha")));
	ComboOptions.Add(MakeShared<FString>(TEXT("Beta")));
	ComboOptions.Add(MakeShared<FString>(TEXT("Gamma")));
	SelectedComboOption = ComboOptions[0];

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(Button, SButton)
			.Text(FText::FromString(TEXT("Test Button")))
			.OnClicked_Lambda([this]()
			{
				++ButtonClickCount;
				return FReply::Handled();
			})
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(SecondButton, SButton)
			.Text(FText::FromString(TEXT("Second Button")))
			.OnClicked_Lambda([this]()
			{
				++SecondButtonClickCount;
				return FReply::Handled();
			})
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(DisabledButton, SButton)
			.IsEnabled(false)
			.Text(FText::FromString(TEXT("Disabled Button")))
			.OnClicked_Lambda([this]()
			{
				++DisabledButtonClickCount;
				return FReply::Handled();
			})
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(TextBox, SEditableTextBox)
			.HintText(FText::FromString(TEXT("Type here")))
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(SearchBox, SSearchBox)
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(CheckBox, SCheckBox)
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(ComboBox, SComboBox<TSharedPtr<FString>>)
			.OptionsSource(&ComboOptions)
			.OnSelectionChanged_Lambda([this](TSharedPtr<FString> NewValue, ESelectInfo::Type)
			{
				SelectedComboOption = NewValue;
			})
			.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
			{
				return SNew(STextBlock).Text(FText::FromString(*Item));
			})
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return FText::FromString(*SelectedComboOption); })
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(Slider, SSlider)
			.Value(0.0f)
			.OnValueChanged_Lambda([this](float NewValue)
			{
				SliderValue = NewValue;
			})
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(SpinBox, SSpinBox<float>)
			.Value_Lambda([this]() { return SpinBoxValue; })
			.OnValueCommitted_Lambda([this](float NewValue, ETextCommit::Type)
			{
				SpinBoxValue = NewValue;
			})
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(StaticLabel, STextBlock)
			.Text(FText::FromString(TEXT("Static Label")))
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(ImageButton, SButton)
			.OnClicked_Lambda([this]()
			{
				++ImageButtonClickCount;
				return FReply::Handled();
			})
			[
				SNew(SBox)
				.WidthOverride(24.0f)
				.HeightOverride(24.0f)
				[
					SAssignNew(ButtonImage, SImage)
				]
			]
		]
	];
}
