// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UI/Widgets/SDMMaterialSelectPrompt.h"

#include "DynamicMaterialEditorStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SDMMaterialSelectPrompt"

void SDMMaterialSelectPrompt::PrivateRegisterAttributes(FSlateAttributeDescriptor::FInitializer&)
{
}

void SDMMaterialSelectPrompt::Construct(const FArguments& InArgs)
{
	SetCanTick(false);

	ChildSlot
	[
		SNew(SBox)
		.HAlign(HAlign_Center)
		.Padding(5.0f, 5.0f, 5.0f, 5.0f)
		[
			SNew(STextBlock)
			.TextStyle(FDynamicMaterialEditorStyle::Get(), "RegularFont")
			.Text(LOCTEXT("NoActiveMaterial", "No active Material Designer Material."))
		]
	];
}

#undef LOCTEXT_NAMESPACE
