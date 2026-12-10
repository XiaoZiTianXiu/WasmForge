// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetDataItemTypeWidget.h"

#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "Columns/SlateDelegateColumns.h"
#include "Elements/Columns/TypedElementFolderColumns.h"
#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "Fonts/SlateFontInfo.h"
#include "Internationalization/Text.h"
#include "Layout/Visibility.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateIconFinder.h"
#include "TedsAssetDataColumns.h"
#include "TedsAssetDataWidgetColumns.h"
#include "UObject/Class.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDataItemTypeWidget)

#define LOCTEXT_NAMESPACE "FAssetDataItemTypeWidgetConstructor"

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Base
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FAssetDataItemTypeWidgetConstructorBase::FAssetDataItemTypeWidgetConstructorBase()
	: FAssetDataWidgetConstructorBase(StaticStruct())
{
}

FAssetDataItemTypeWidgetConstructorBase::FAssetDataItemTypeWidgetConstructorBase(const UScriptStruct* InTypeInfo)
	: FAssetDataWidgetConstructorBase(InTypeInfo)
{
}

TSharedPtr<SWidget> FAssetDataItemTypeWidgetConstructorBase::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	const FAssetClassColumn* ClassCol = DataStorage->GetColumn<FAssetClassColumn>(TargetRow);

	FText ClassDisplayName;
	FSlateColor IconColor = FSlateColor::UseForeground();
	const UClass* FoundClass = nullptr;
	const FSlateBrush* IconBrush = FAppStyle::GetDefaultBrush();
	if (ClassCol)
	{
		FoundClass = FindObject<UClass>(ClassCol->ClassPath);
		if (const UAssetDefinitionRegistry* AssetDefinitionRegistry = UAssetDefinitionRegistry::Get())
		{
			if (FoundClass)
			{
				if (const UAssetDefinition* AssetDefinition = AssetDefinitionRegistry->GetAssetDefinitionForClass(FoundClass))
				{
					ClassDisplayName = AssetDefinition->GetAssetDisplayName();
					IconColor = FSlateColor(AssetDefinition->GetAssetColor());
					if (const FSlateBrush* DefinitionIcon = AssetDefinition->GetIconBrush(FAssetData(), ClassCol->ClassPath.GetAssetName()))
					{
						IconBrush = DefinitionIcon;
					}
				}
			}
		}

		if (ClassDisplayName.IsEmpty())
		{
			const FName ClassLeaf = ClassCol->ClassPath.GetAssetName();
			if (!ClassLeaf.IsNone())
			{
				ClassDisplayName = FText::FromName(ClassLeaf);
			}
		}

		if (IconBrush == nullptr || IconBrush == FAppStyle::GetDefaultBrush())
		{
			IconBrush = FSlateIconFinder::FindIconForClass(FoundClass).GetIcon();
		}
	}
	else if (DataStorage->HasColumns<FFolderTag>(TargetRow))
	{
		ClassDisplayName = LOCTEXT("AssetClassFolder", "Folder");
		const FFolderTypeColumn_Experimental* FolderTypeCol = DataStorage->GetColumn<FFolderTypeColumn_Experimental>(TargetRow);
		IconBrush = TedsAssetDataHelper::GetFolderIconBrush(FolderTypeCol ? FolderTypeCol->FolderType : EFolderType::Normal);
	}

	if (ClassDisplayName.IsEmpty())
	{
		return SNullWidget::NullWidget;
	}

	return TedsAssetDataHelper::MakeIconValueRow(IconBrush, IconColor, ClassDisplayName, GetStyleName());
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Cell
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FAssetDataItemTypeWidgetConstructor::FAssetDataItemTypeWidgetConstructor()
	: FAssetDataItemTypeWidgetConstructorBase(StaticStruct())
{
}

TSharedPtr<SWidget> FAssetDataItemTypeWidgetConstructor::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	UE::Editor::DataStorage::FAttributeBinder Binder(TargetRow, DataStorage);
	UE::Editor::DataStorage::FAttributeBinder WidgetBinder(WidgetRow, DataStorage);

	const bool bIsFolder = DataStorage->HasColumns<FFolderTag>(TargetRow);

	return SNew(STextBlock)
		.Font(WidgetBinder.BindData(&FFontStyleColumn_Experimental::FontInfo, FAppStyle::GetFontStyle("NormalFont")))
		.Visibility(WidgetBinder.BindData(&FWidgetVisibilityColumn_Experimental::Visibility, EVisibility::Visible))
		.OverflowPolicy(WidgetBinder.BindData(&FTextOverflowPolicyColumn_Experimental::OverflowPolicy, ETextOverflowPolicy::Ellipsis).Get())
		.ColorAndOpacity(WidgetBinder.BindEventAttribute(&FOnGetWidgetColorAndOpacityColumn_Experimental::OnGetWidgetColorAndOpacity, FSlateColor::UseForeground()))
		.Text(Binder.BindData(&FAssetClassColumn::ClassPath, [bIsFolder](FTopLevelAssetPath InClassPath)
		{
			if (bIsFolder)
			{
				return LOCTEXT("AssetClassFolder", "Folder");
			}

			if (const UAssetDefinitionRegistry* AssetDefinitionRegistry = UAssetDefinitionRegistry::Get())
			{
				if (const UClass* FoundClass = FindObject<UClass>(InClassPath))
				{
					if (const UAssetDefinition* AssetDefinition = AssetDefinitionRegistry->GetAssetDefinitionForClass(FoundClass))
					{
						return AssetDefinition->GetAssetDisplayName();
					}
				}
			}
			return LOCTEXT("AssetClass_Invalid", "Invalid or not found");
		}));
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                  Tooltip
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FAssetDataItemTypeTooltipWidgetConstructor::FAssetDataItemTypeTooltipWidgetConstructor()
	: FAssetDataItemTypeWidgetConstructorBase(StaticStruct())
{
}

FName FAssetDataItemTypeTooltipWidgetConstructor::GetStyleName() const
{
	static const FName Tooltip("Tooltip");
	return Tooltip;
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                   Factory
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

void UAssetDataItemTypeWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;
	DataStorageUi.RegisterWidgetFactory<FAssetDataItemTypeTooltipWidgetConstructor>(
		UE::TedsAssetData::AssetWidgetFactoryHelper::FindTooltipPurpose(DataStorageUi),
		TColumn<FAssetClassColumn>() || TColumn<FFolderTag>());
	DataStorageUi.RegisterWidgetFactory<FAssetDataItemTypeWidgetConstructor>(
		DataStorageUi.FindPurpose(DataStorageUi.GetGeneralWidgetPurposeID()),
		TColumn<FAssetClassColumn>() || TColumn<FFolderTag>());
}

#undef LOCTEXT_NAMESPACE
