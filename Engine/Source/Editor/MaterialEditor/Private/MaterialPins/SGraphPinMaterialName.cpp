// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialEditor/MaterialPins/SGraphPinMaterialName.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SSearchableComboBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

void SGraphPinMaterialName::Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj)
{
	OptionsList = InArgs._OptionsList;
	SGraphPin::Construct(SGraphPin::FArguments(), InGraphPinObj);
}

TSharedRef<SWidget> SGraphPinMaterialName::GetDefaultValueWidget()
{
	if (OptionsList.IsEmpty())
	{
		return SGraphPin::GetDefaultValueWidget();
	}

	const FString CurrentValue = GraphPinObj->GetDefaultAsString();
	const TSharedPtr<FString>* InitialSelection = OptionsList.FindByPredicate([&CurrentValue](TSharedPtr<FString> const& Item) { return Item.IsValid() && *Item == CurrentValue; }
	);

	return SNew(SBox)
		.MinDesiredWidth(18.0f)
		.MaxDesiredWidth(400.0f)
		[
			SAssignNew(ComboBox, SSearchableComboBox)
				.OptionsSource(&OptionsList)
				.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
				.IsEnabled(this, &SGraphPin::GetDefaultValueIsEditable)
				.OnGenerateWidget(this, &SGraphPinMaterialName::GenerateComboBoxEntry)
				.OnSelectionChanged(this, &SGraphPinMaterialName::HandleSelectionChanged)
				.ContentPadding(3.0f)
				.InitiallySelectedItem(InitialSelection ? *InitialSelection : nullptr)
				.Content()
				[
					SNew(STextBlock)
						.Text(this, &SGraphPinMaterialName::GetTypeInValue)
						.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"))
				]
		];
}

FText SGraphPinMaterialName::GetTypeInValue() const
{
	return FText::FromString(GraphPinObj->GetDefaultAsString());
}

void SGraphPinMaterialName::HandleSelectionChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo)
{
	if (!NewSelection.IsValid())
	{
		return;
	}

	if (!GraphPinObj->GetDefaultAsString().Equals(*NewSelection))
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MaterialGraphEditor", "ChangeMaterialNamePinValue", "Change Name Pin Value"));
		GraphPinObj->Modify();
		GraphPinObj->GetSchema()->TrySetDefaultValue(*GraphPinObj, *NewSelection);
	}
}

TSharedRef<SWidget> SGraphPinMaterialName::GenerateComboBoxEntry(TSharedPtr<FString> Value)
{
	return SNew(STextBlock)
		.Text(FText::FromString(Value.IsValid() ? *Value : FString()))
		.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"));
}
