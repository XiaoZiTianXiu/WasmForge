// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "TedsAssetDataHelper.h"
#include "Widgets/AssetDataWidgetConstructorBase.h"

#include "AssetDataItemAttributeWidget.generated.h"

UCLASS()
class UItemAttributeWidgetFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UItemAttributeWidgetFactory() override = default;

	TEDSASSETDATA_API virtual void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
		UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};

USTRUCT()
struct FItemAttributeWidgetConstructorBase : public FAssetDataWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FItemAttributeWidgetConstructorBase();
	explicit FItemAttributeWidgetConstructorBase(const UScriptStruct* InTypeInfo);
	~FItemAttributeWidgetConstructorBase() override = default;

	TEDSASSETDATA_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

// General-purpose column-row variant (value only, label suppressed).
USTRUCT()
struct FItemAttributeWidgetConstructor : public FItemAttributeWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FItemAttributeWidgetConstructor();
	~FItemAttributeWidgetConstructor() override = default;
};

USTRUCT()
struct FItemAttributeTooltipWidgetConstructor : public FItemAttributeWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FItemAttributeTooltipWidgetConstructor();
	~FItemAttributeTooltipWidgetConstructor() override = default;

	virtual FName GetStyleName() const override;

protected:
	TEDSASSETDATA_API virtual TSharedRef<SWidget> MakeBody(
		const FText& Label,
		const TAttribute<FText>& Value,
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::RowHandle WidgetRow) const override;
};
