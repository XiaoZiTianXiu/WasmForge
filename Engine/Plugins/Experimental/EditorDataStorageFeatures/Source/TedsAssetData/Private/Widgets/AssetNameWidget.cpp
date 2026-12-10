// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetNameWidget.h"

#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "Fonts/SlateFontInfo.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "TedsAssetDataColumns.h"
#include "UObject/NameTypes.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetNameWidget)

#define LOCTEXT_NAMESPACE "AssetNameWidget"

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                   Sorters
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

namespace UE::Editor::DataStorage
{
	//
	// No slash
	//

	FText FAssetNameWidgetSorter_NoSlash::GetShortName() const
	{
		return LOCTEXT("FAssetNameWidgetSorter_NoSlashName", "No slash");
	}

	int32 FAssetNameWidgetSorter_NoSlash::Compare(const FAssetNameColumn& Left, const FAssetNameColumn& Right) const
	{
		return TSortNameView(TSortByName<ESortByNameFlags::RemoveLeadingSlash>{}, Left.Name).Compare(Right.Name);
	}

	FPrefixInfo FAssetNameWidgetSorter_NoSlash::CalculatePrefix(const FAssetNameColumn& Column, uint32 ByteIndex) const
	{
		return CreateSortPrefix(ByteIndex, TSortNameView(TSortByName<ESortByNameFlags::RemoveLeadingSlash>{}, Column.Name));
	}

	//
	// With slash
	//

	FText FAssetNameWidgetSorter_WithSlash::GetShortName() const
	{
		return LOCTEXT("FAssetNameWidgetSorter_WithSlashName", "With slash");
	}

	int32 FAssetNameWidgetSorter_WithSlash::Compare(const FAssetNameColumn& Left, const FAssetNameColumn& Right) const
	{
		return TSortNameView(TSortByName<>{}, Left.Name).Compare(Right.Name);
	}

	FPrefixInfo FAssetNameWidgetSorter_WithSlash::CalculatePrefix(const FAssetNameColumn& Column, uint32 ByteIndex) const
	{
		return CreateSortPrefix(ByteIndex, TSortNameView(TSortByName<>{}, Column.Name));
	}
} // namespace UE::Editor::DataStorage

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Base
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FAssetNameWidgetConstructorBase::FAssetNameWidgetConstructorBase()
	: FAssetDataWidgetConstructorBase(StaticStruct())
{
}

FAssetNameWidgetConstructorBase::FAssetNameWidgetConstructorBase(const UScriptStruct* InTypeInfo)
	: FAssetDataWidgetConstructorBase(InTypeInfo)
{
}

TSharedPtr<SWidget> FAssetNameWidgetConstructorBase::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	UE::Editor::DataStorage::FAttributeBinder Binder(TargetRow, DataStorage);

	return TedsAssetDataHelper::MakeValueRow(Binder.BindText(&FAssetNameColumn::Name), GetStyleName());
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Cell
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FAssetNameWidgetConstructor::FAssetNameWidgetConstructor()
	: FAssetNameWidgetConstructorBase(StaticStruct())
{
}

TArray<TSharedPtr<const UE::Editor::DataStorage::FColumnSorterInterface>> FAssetNameWidgetConstructor::ConstructColumnSorters(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;
	return TArray<TSharedPtr<const FColumnSorterInterface>>(
		{
			MakeShared<FAssetNameWidgetSorter_NoSlash>(),
			MakeShared<FAssetNameWidgetSorter_WithSlash>()
		});
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                  Tooltip
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FAssetNameTooltipWidgetConstructor::FAssetNameTooltipWidgetConstructor()
	: FAssetNameWidgetConstructorBase(StaticStruct())
{
}

FName FAssetNameTooltipWidgetConstructor::GetStyleName() const
{
	static const FName Tooltip("Tooltip");
	return Tooltip;
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                   Factory
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

void UAssetNameWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;
	DataStorageUi.RegisterWidgetFactory<FAssetNameTooltipWidgetConstructor>(
		UE::TedsAssetData::AssetWidgetFactoryHelper::FindTooltipPurpose(DataStorageUi),
		TColumn<FAssetNameColumn>());
	DataStorageUi.RegisterWidgetFactory<FAssetNameWidgetConstructor>(
		DataStorageUi.FindPurpose(DataStorageUi.GetGeneralWidgetPurposeID()),
		TColumn<FAssetNameColumn>());
}

#undef LOCTEXT_NAMESPACE
