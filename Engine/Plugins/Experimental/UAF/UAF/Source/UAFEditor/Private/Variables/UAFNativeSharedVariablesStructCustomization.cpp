// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFNativeSharedVariablesStructCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Framework/Application/SlateApplication.h"
#include "Modules/ModuleManager.h"
#include "PropertyHandle.h"
#include "StructViewerModule.h"
#include "Variables/UAFNativeSharedVariablesStructs.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFNativeSharedVariablesStructCustomization"

namespace UE::UAF::Editor
{

bool FNativeSharedVariablesStructPropertyTypeIdentifier::IsPropertyTypeCustomized(const IPropertyHandle& InPropertyHandle) const
{
	static const FName META_CustomWidget("CustomWidget");
	return InPropertyHandle.GetMetaData(META_CustomWidget) == TEXT("UAFNativeSharedVariablesStruct");
}

void FNativeSharedVariablesStructCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	PropertyHandle = InPropertyHandle;

	InHeaderRow
	.NameContent()
	[
		InPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(250.0f)
	[
		SNew(SComboButton)
		.OnGetMenuContent(this, &FNativeSharedVariablesStructCustomization::MakePicker)
		.ButtonContent()
		[
			SNew(STextBlock)
			.Text(this, &FNativeSharedVariablesStructCustomization::GetValueText)
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
	];
}

TSharedRef<SWidget> FNativeSharedVariablesStructCustomization::MakePicker()
{
	FStructViewerInitializationOptions Options;
	Options.Mode = EStructViewerMode::StructPicker;
	Options.StructFilter = MakeNativeSharedVariablesStructFilter();
	Options.bShowNoneOption = true;
	Options.bShowUnloadedStructs = false;

	FStructViewerModule& StructViewerModule = FModuleManager::LoadModuleChecked<FStructViewerModule>("StructViewer");
	return SNew(SBox)
		.WidthOverride(300.0f)
		.HeightOverride(400.0f)
		[
			StructViewerModule.CreateStructViewer(Options, FOnStructPicked::CreateSP(this, &FNativeSharedVariablesStructCustomization::OnStructPicked))
		];
}

void FNativeSharedVariablesStructCustomization::OnStructPicked(const UScriptStruct* InStruct)
{
	FSlateApplication::Get().DismissAllMenus();
	PropertyHandle->SetValue(InStruct);
}

FText FNativeSharedVariablesStructCustomization::GetValueText() const
{
	const UObject* Value = nullptr;
	switch (PropertyHandle->GetValue(Value))
	{
	case FPropertyAccess::MultipleValues:
		return LOCTEXT("MultipleValues", "Multiple Values");
	case FPropertyAccess::Success:
		if (const UScriptStruct* Struct = Cast<UScriptStruct>(Value))
		{
			return Struct->GetDisplayNameText();
		}
		break;
	default:
		break;
	}
	return LOCTEXT("None", "None");
}

}

#undef LOCTEXT_NAMESPACE
