// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SWEInputTestPanel.h"
#include "SWEInputRecorder.h"
#include "Internationalization/Text.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"

void SWEInputTestPanel::Construct(const FArguments& InArgs)
{
	constexpr float ScrollBoxHeight = 120.0f;
	constexpr float InputRecorderSize = 80.0f;
	constexpr int32 RowCount = 12;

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
			SAssignNew(PreciseButton, SButton)
			.ClickMethod(EButtonClickMethod::PreciseClick)
			.Text(FText::FromString(TEXT("Precise Button")))
			.OnClicked_Lambda([this]()
			{
				++PreciseButtonClickCount;
				return FReply::Handled();
			})
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SNew(SBox)
			.HeightOverride(ScrollBoxHeight)
			[
				SAssignNew(ScrollBox, SScrollBox)
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4).HAlign(HAlign_Left)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox)
				.WidthOverride(InputRecorderSize)
				.HeightOverride(InputRecorderSize)
				[
					SAssignNew(InputRecorder, SWEInputRecorder)
				]
			]

			+ SHorizontalBox::Slot().AutoWidth().Padding(40.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(InputRecorderSize)
				.HeightOverride(InputRecorderSize)
				[
					SAssignNew(DropRecorder, SWEInputRecorder)
				]
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SNew(SBox)
			.IsEnabled(false)
			[
				SAssignNew(ButtonInDisabledBox, SButton)
				.Text(FText::FromString(TEXT("In Disabled Box")))
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SNew(SOverlay)

			+ SOverlay::Slot()
			[
				SAssignNew(HalfCoveredButton, SButton)
				.Text(FText::FromString(TEXT("Half Covered")))
			]

			+ SOverlay::Slot()
			[
				// Left to right whatever the culture, so the cover is on the right half.
				SNew(SHorizontalBox)
				.FlowDirectionPreference(EFlowDirectionPreference::LeftToRight)

				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SNullWidget::NullWidget
				]

				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Cover")))
				]
			]
		]
	];

	for (int32 Row = 1; Row <= RowCount; ++Row)
	{
		TSharedPtr<SButton> RowButton;
		ScrollBox->AddSlot()
		[
			SAssignNew(RowButton, SButton)
			.Text(FText::FromString(FString::Printf(TEXT("Row %d"), Row)))
		];

		if (Row == 1)
		{
			FirstRow = RowButton;
		}
		LastRow = RowButton;
	}
}
