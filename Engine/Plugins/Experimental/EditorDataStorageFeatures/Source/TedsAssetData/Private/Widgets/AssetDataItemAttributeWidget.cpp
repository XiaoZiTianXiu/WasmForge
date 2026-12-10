// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetDataItemAttributeWidget.h"

#include "AssetRegistry/AssetData.h"
#include "Experimental/ContentBrowserExtensionUtils.h"
#include "Internationalization/Text.h"
#include "TedsAssetDataColumns.h"
#include "TedsAssetDataHelper.h"
#include "TedsAssetDataStructs.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "Widgets/SNullWidget.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDataItemAttributeWidget)

#define LOCTEXT_NAMESPACE "AssetDataItemAttributeWidget"

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                   Factory
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

void UItemAttributeWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;
	const RowHandle TooltipRow = UE::TedsAssetData::AssetWidgetFactoryHelper::FindTooltipPurpose(DataStorageUi);
	const RowHandle GeneralRow = DataStorageUi.FindPurpose(DataStorageUi.GetGeneralWidgetPurposeID());

	DataStorageUi.RegisterWidgetFactory<FItemAttributeTooltipWidgetConstructor>(
		TooltipRow, TColumn<FItemTextAttributeColumn_Experimental>());
	DataStorageUi.RegisterWidgetFactory<FItemAttributeTooltipWidgetConstructor>(
		TooltipRow, TColumn<FItemStringAttributeColumn_Experimental>());

	DataStorageUi.RegisterWidgetFactory<FItemAttributeWidgetConstructor>(
		GeneralRow, TColumn<FItemTextAttributeColumn_Experimental>());
	DataStorageUi.RegisterWidgetFactory<FItemAttributeWidgetConstructor>(
		GeneralRow, TColumn<FItemStringAttributeColumn_Experimental>());
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Base
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FItemAttributeWidgetConstructorBase::FItemAttributeWidgetConstructorBase()
	: FAssetDataWidgetConstructorBase(StaticStruct())
{
}

FItemAttributeWidgetConstructorBase::FItemAttributeWidgetConstructorBase(const UScriptStruct* InTypeInfo)
	: FAssetDataWidgetConstructorBase(InTypeInfo)
{
}

TSharedPtr<SWidget> FItemAttributeWidgetConstructorBase::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;

	const FItemAttributeBaseColumn_Experimental* AttributeBase = nullptr;
	FText ValueText;
	FString ValueString;
	FName AttributeName;
	bool bValueAlreadyFormatted = false;

	if (const FItemTextAttributeColumn_Experimental* TextColumn = DataStorage->GetColumn<FItemTextAttributeColumn_Experimental>(TargetRow))
	{
		AttributeBase = TextColumn;
		ValueText = TextColumn->Value;
		ValueString = TextColumn->Value.ToString();
		bValueAlreadyFormatted = true;
	}
	else if (const FName* DynamicIdentifier = MatchedDynamicTemplates.Find(FItemStringAttributeColumn_Experimental::StaticStruct()))
	{
		if (const FItemStringAttributeColumn_Experimental* StringColumn =
			DataStorage->GetColumn<FItemStringAttributeColumn_Experimental>(TargetRow, *DynamicIdentifier))
		{
			AttributeBase = StringColumn;
			ValueString = StringColumn->Value;
			AttributeName = *DynamicIdentifier;
		}
	}

	if (!AttributeBase || !AttributeBase->AttributeMetadata.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	const UE::Editor::AssetData::FItemAttributeMetadata& Metadata = *AttributeBase->AttributeMetadata;

	if (Metadata.TagType == UObject::FAssetRegistryTag::TT_Hidden || Metadata.DisplayName.IsEmpty())
	{
		return SNullWidget::NullWidget;
	}

	if (!bValueAlreadyFormatted)
	{
		FAssetData AssetDataForFallback;
		if (const FAssetDataColumn_Experimental* AssetDataColumn = DataStorage->GetColumn<FAssetDataColumn_Experimental>(TargetRow))
		{
			AssetDataForFallback = AssetDataColumn->AssetData;
		}

		ValueText = UE::Editor::ContentBrowser::ExtensionUtils::FormatAssetTagValueForDisplay(
			Metadata.TagType, Metadata.DisplayFlags, ValueString, AssetDataForFallback, AttributeName);
	}

	if (ValueText.IsEmpty())
	{
		return SNullWidget::NullWidget;
	}

	if (!Metadata.Suffix.IsEmpty())
	{
		ValueText = FText::Format(LOCTEXT("DisplayTagSuffixFmt", "{0} {1}"), ValueText, Metadata.Suffix);
	}

	return MakeBody(Metadata.DisplayName, ValueText, DataStorage, WidgetRow);
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Cell
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FItemAttributeWidgetConstructor::FItemAttributeWidgetConstructor()
	: FItemAttributeWidgetConstructorBase(StaticStruct())
{
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                  Tooltip
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FItemAttributeTooltipWidgetConstructor::FItemAttributeTooltipWidgetConstructor()
	: FItemAttributeWidgetConstructorBase(StaticStruct())
{
}

TSharedRef<SWidget> FItemAttributeTooltipWidgetConstructor::MakeBody(
	const FText& Label,
	const TAttribute<FText>& Value,
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::RowHandle WidgetRow) const
{
	return TedsAssetDataHelper::MakeHorizontalLabelValueRow(Label, Value, GetStyleName());
}

FName FItemAttributeTooltipWidgetConstructor::GetStyleName() const
{
	static const FName Tooltip("Tooltip");
	return Tooltip;
}

#undef LOCTEXT_NAMESPACE
