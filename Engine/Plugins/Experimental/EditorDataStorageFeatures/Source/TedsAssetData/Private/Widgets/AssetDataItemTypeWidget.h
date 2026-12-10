// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "TedsAssetDataHelper.h"
#include "Widgets/AssetDataWidgetConstructorBase.h"

#include "AssetDataItemTypeWidget.generated.h"

// Renders the asset class display name with icon (tinted by asset color)
USTRUCT()
struct FAssetDataItemTypeWidgetConstructorBase : public FAssetDataWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FAssetDataItemTypeWidgetConstructorBase();
	explicit FAssetDataItemTypeWidgetConstructorBase(const UScriptStruct* InTypeInfo);
	~FAssetDataItemTypeWidgetConstructorBase() override = default;

	TEDSASSETDATA_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

USTRUCT()
struct FAssetDataItemTypeTooltipWidgetConstructor : public FAssetDataItemTypeWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FAssetDataItemTypeTooltipWidgetConstructor();
	~FAssetDataItemTypeTooltipWidgetConstructor() override = default;

	virtual FName GetStyleName() const override;
};

// Widget to show Item type (folder/material/mesh etc...)
USTRUCT()
struct FAssetDataItemTypeWidgetConstructor : public FAssetDataItemTypeWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FAssetDataItemTypeWidgetConstructor();
	~FAssetDataItemTypeWidgetConstructor() override = default;

	TEDSASSETDATA_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

UCLASS()
class UAssetDataItemTypeWidgetFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UAssetDataItemTypeWidgetFactory() override = default;

	TEDSASSETDATA_API virtual void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
		UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};
