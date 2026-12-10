// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetDataDiskSizeWidget.h"

#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "Internationalization/Text.h"
#include "TedsAssetDataColumns.h"
#include "TedsAssetDataHelper.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDataDiskSizeWidget)

#define LOCTEXT_NAMESPACE "AssetDataDiskSizeWidget"

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Base
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FDiskSizeWidgetConstructorBase::FDiskSizeWidgetConstructorBase()
	: FAssetDataWidgetConstructorBase(StaticStruct())
{
}

FDiskSizeWidgetConstructorBase::FDiskSizeWidgetConstructorBase(const UScriptStruct* InTypeInfo)
	: FAssetDataWidgetConstructorBase(InTypeInfo)
{
}

TSharedPtr<SWidget> FDiskSizeWidgetConstructorBase::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	UE::Editor::DataStorage::FAttributeBinder Binder(TargetRow, DataStorage);

	return MakeBody(
		LOCTEXT("SizeKey", "Disk Size"),
		Binder.BindData(&FDiskSizeColumn::DiskSize, [](int64 InDiskSize)
		{
			return FText::AsMemory(InDiskSize);
		}),
		DataStorage, WidgetRow);
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                    Cell
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FDiskSizeWidgetConstructor::FDiskSizeWidgetConstructor()
	: FDiskSizeWidgetConstructorBase(StaticStruct())
{
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                  Tooltip
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

FDiskSizeTooltipWidgetConstructor::FDiskSizeTooltipWidgetConstructor()
	: FDiskSizeWidgetConstructorBase(StaticStruct())
{
}

TSharedRef<SWidget> FDiskSizeTooltipWidgetConstructor::MakeBody(
	const FText& Label,
	const TAttribute<FText>& Value,
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::RowHandle WidgetRow) const
{
	return TedsAssetDataHelper::MakeHorizontalLabelValueRow(Label, Value, GetStyleName());
}

FName FDiskSizeTooltipWidgetConstructor::GetStyleName() const
{
	static const FName Tooltip("Tooltip");
	return Tooltip;
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
//                                   Factory
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

void UDiskSizeWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;
	DataStorageUi.RegisterWidgetFactory<FDiskSizeTooltipWidgetConstructor>(
		UE::TedsAssetData::AssetWidgetFactoryHelper::FindTooltipPurpose(DataStorageUi),
		TColumn<FDiskSizeColumn>());
	DataStorageUi.RegisterWidgetFactory<FDiskSizeWidgetConstructor>(
		DataStorageUi.FindPurpose(DataStorageUi.GetGeneralWidgetPurposeID()),
		TColumn<FDiskSizeColumn>());
}

#undef LOCTEXT_NAMESPACE
