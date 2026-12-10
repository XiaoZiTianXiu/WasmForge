// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "STabButton.h"

#include "ConcertFrontendStyle.h"

#include "Widgets/Input/SCheckBox.h"

namespace UE::MultiUserClient
{
	void STabButton::Construct(const FArguments& InArgs)
	{
		OnActivatedDelegate = InArgs._OnActivated;
		
		ChildSlot
		[
			SNew(SCheckBox)
			.Style(FConcertFrontendStyle::Get(), TEXT("Concert.TabButton"))
			.IsChecked(this, &STabButton::IsChecked)
            .OnCheckStateChanged(this, &STabButton::OnButtonClicked)
			[
				InArgs._ButtonContent.Widget
			]
		];
	}

	ECheckBoxState STabButton::IsChecked() const
	{
		return bIsActive ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	}

	void STabButton::OnButtonClicked(ECheckBoxState NewState)
	{
		if (!bIsActive)
		{
			bIsActive = true;
			OnActivatedDelegate.ExecuteIfBound();
		}
	}
}
