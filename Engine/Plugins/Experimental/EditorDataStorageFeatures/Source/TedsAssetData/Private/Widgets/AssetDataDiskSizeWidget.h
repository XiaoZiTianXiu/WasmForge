// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "TedsAssetDataHelper.h"
#include "Widgets/AssetDataWidgetConstructorBase.h"

#include "AssetDataDiskSizeWidget.generated.h"

USTRUCT()
struct FDiskSizeWidgetConstructorBase : public FAssetDataWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FDiskSizeWidgetConstructorBase();
	explicit FDiskSizeWidgetConstructorBase(const UScriptStruct* InTypeInfo);
	~FDiskSizeWidgetConstructorBase() override = default;

	TEDSASSETDATA_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

USTRUCT()
struct FDiskSizeTooltipWidgetConstructor : public FDiskSizeWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FDiskSizeTooltipWidgetConstructor();
	~FDiskSizeTooltipWidgetConstructor() override = default;

	virtual FName GetStyleName() const override;

protected:
	TEDSASSETDATA_API virtual TSharedRef<SWidget> MakeBody(
		const FText& Label, 
		const TAttribute<FText>& Value, 
		UE::Editor::DataStorage::ICoreProvider* DataStorage, 
		UE::Editor::DataStorage::RowHandle WidgetRow) const override;
};

// General-purpose column-row variant for FDiskSizeColumn (label suppressed).
USTRUCT()
struct FDiskSizeWidgetConstructor : public FDiskSizeWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FDiskSizeWidgetConstructor();
	~FDiskSizeWidgetConstructor() override = default;
};

UCLASS()
class UDiskSizeWidgetFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UDiskSizeWidgetFactory() override = default;

	TEDSASSETDATA_API virtual void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
		UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};
