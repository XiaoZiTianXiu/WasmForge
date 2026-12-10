// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "STabArea.h"

#include "STabButton.h"

#include "Widgets/SBoxPanel.h"

namespace UE::ControlRigEditor
{
void STabArea::Construct(const FArguments& InArgs)
{
	const TSharedRef<SHorizontalBox> Content = SNew(SHorizontalBox);
	for (const FTabEntry& Entry : InArgs._Tabs)
	{
		const int32 ButtonIndex = TabButtons.Num();
		
		TSharedPtr<STabButton> Button;
		Content->AddSlot()
			.Padding(InArgs._Padding)
			.FillContentWidth(1.f) // This causes all buttons have the same width and grow until all their desired sizes have been reached.
			.MinWidth(Entry.MinButtonSlotWidth) 
			[
				SAssignNew(Button, STabButton)
				.OnActivated_Lambda([this, OnTabSelected = Entry.OnTabSelected, ButtonIndex]()
				{
					OnButtonActivated(ButtonIndex);
					OnTabSelected.ExecuteIfBound();
				})
				[
					Entry.ButtonContent.Widget
				]
			];

		TabButtons.Emplace(Button.ToSharedRef());
	}

	if (ensure(TabButtons.IsValidIndex(InArgs._ActiveTabIndex)))
	{
		TabButtons[InArgs._ActiveTabIndex]->Activate();
	}
	
	ChildSlot
		// The buttons should be centered (i.e. padd equally on left and right if there's space left over)
		.HAlign(HAlign_Center)
	[
		Content
	];
}

void STabArea::SetButtonActivated(int32 ButtonIndex)
{
	if (ensure(TabButtons.IsValidIndex(ButtonIndex)))
	{
		TabButtons[ButtonIndex]->Activate();
		OnButtonActivated(ButtonIndex);
	}
}

void STabArea::OnButtonActivated(int32 ButtonIndex)
{
	for (int32 i = 0; i < TabButtons.Num(); ++i)
	{
		if (ButtonIndex != i)
		{
			TabButtons[i]->Deactivate();
		}
	}
}
}
