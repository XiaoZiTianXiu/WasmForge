// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SAvaLevelViewportStatusBar.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAvaLevelViewportStatusBarButtons.h"
#include "Widgets/SAvaLevelViewportStatusBarTransformSettings.h"
#include "Widgets/SBoxPanel.h"

void SAvaLevelViewportStatusBar::Construct(const FArguments& InArgs, TSharedPtr<SAvaLevelViewportFrame> InViewportFrame)
{
	ViewportFrameWeak = InViewportFrame;
	
	ChildSlot
	[
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SBox)
			.HAlign(EHorizontalAlignment::HAlign_Fill)
			.VAlign(EVerticalAlignment::VAlign_Center)
			.MinDesiredWidth(250.f)
			[
				SNew(SAvaLevelViewportStatusBarTransformSettings, InViewportFrame)
			]
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		[
			SNew(SBox)
			.HAlign(EHorizontalAlignment::HAlign_Right)
			.VAlign(EVerticalAlignment::VAlign_Center)
			[
				SNew(SAvaLevelViewportStatusBarButtons, InViewportFrame)
			]
		]
	];
}
