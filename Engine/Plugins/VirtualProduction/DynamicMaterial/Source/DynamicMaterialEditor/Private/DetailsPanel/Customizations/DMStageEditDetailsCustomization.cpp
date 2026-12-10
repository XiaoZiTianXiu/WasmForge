// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailsPanel/Customizations/DMStageEditDetailsCustomization.h"

#include "DetailWidgetRow.h"
#include "PropertyHandle.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DMStageEditDetailsCustomization"

TSharedRef<IPropertyTypeCustomization> FDMStageEditDetailsCustomization::MakeInstance()
{
	return MakeShared<FDMStageEditDetailsCustomization>();
}

void FDMStageEditDetailsCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InStructPropertyHandle
	, FDetailWidgetRow& HeaderRow
	, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	StructPropertyHandle = InStructPropertyHandle;

	HeaderRow
		.NameContent()
		[
			StructPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			StructPropertyHandle->CreatePropertyNameWidget()
		];
}

#undef LOCTEXT_NAMESPACE
