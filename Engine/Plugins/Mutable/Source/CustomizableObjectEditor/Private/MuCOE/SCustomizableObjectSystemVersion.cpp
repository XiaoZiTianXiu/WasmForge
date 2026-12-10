// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/SCustomizableObjectSystemVersion.h"

#include "MuCO/ICustomizableObjectModule.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

struct FGeometry;


void SCustomizableObjectSystemVersion::Construct( const FArguments& InArgs )
{
	FString Version = ICustomizableObjectModule::Get().GetPluginVersion();

	ChildSlot
	[
		SNew( SVerticalBox )

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SGridPanel)
			+ SGridPanel::Slot(0, 0)
		.Padding(2)
		[
			SNew(STextBlock)
				.Text(FText::FromString("v:"))
			]
			+SGridPanel::Slot(1,0)
			.Padding(2)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Version))
			]			
		]
	];

}


void SCustomizableObjectSystemVersion::Tick( const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime )
{
	SCompoundWidget::Tick( AllottedGeometry, InCurrentTime, InDeltaTime );
}




