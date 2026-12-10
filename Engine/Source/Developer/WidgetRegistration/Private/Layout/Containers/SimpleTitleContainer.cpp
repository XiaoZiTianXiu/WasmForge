// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layout/Containers/SimpleTitleContainer.h"

#include "Styling/StyleColors.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

FSimpleTitleContainer::FSimpleTitleContainer(const FSimpleTitleContainerArgs& Args):
	FHeaderAndBodyContainer( Args ) 
	, Title(Args.Title)
{
	TSharedRef<FSlateBuilder> Header = MakeShared<FSlateBuilder>
	(
		SNew (SHorizontalBox )
		+ SHorizontalBox::Slot().HAlign( HAlign_Left ).VAlign( VAlign_Center ).FillWidth( 1.f )
		.Padding(2.f, 4.f, 0.f, 4.f )
		[
			SNew(STextBlock)
			.Text( Title )
		]
	);
	SetHeader( Header );
}

FSimpleTitleContainer::FSimpleTitleContainer( FSimpleTitleContainerArgs&& Args ) :
	FSimpleTitleContainer( Args )
{
}
