// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDoNotShowAgainDialog.h"

#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UnrealMultiUserUI.SDoNotShowAgainDialog"

void UE::MultiUserServer::SDoNotShowAgainDialog::Construct(const FArguments& InArgs)
{
	SCustomDialog::Construct(
		SCustomDialog::FArguments()
		.Title(InArgs._Title)
		.Buttons(InArgs._Buttons)
		.Content()
		[
			SNew(SVerticalBox)
			
			+SVerticalBox::Slot()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Top)
			.FillHeight(1.f)
			.Padding(0, 5, 0, 10)
			[
				InArgs._Content.Widget
			]

			+SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.Padding(0, 5, 0, 10)
			[
				SNew(SHorizontalBox)
				
				+SHorizontalBox::Slot()
				.AutoWidth()
				[
					SAssignNew(DoNotShowAgainCheckbox, SCheckBox)
				]
				
				+SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("DoNotShowAgain", "Do not show again"))
				]
				
			]
		]
		.OnClosed_Lambda([this, Callback = InArgs._DoNotShowAgainCallback]()
		{
			Callback.Execute(DoNotShowAgainCheckbox->IsChecked());
		})
	);
}

#undef LOCTEXT_NAMESPACE
