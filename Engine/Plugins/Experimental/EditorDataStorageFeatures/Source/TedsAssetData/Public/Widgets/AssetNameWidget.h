// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TedsAssetDataColumns.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Internationalization/Text.h"
#include "UObject/ObjectMacros.h"
#include "TedsAssetDataHelper.h"
#include "Widgets/AssetDataWidgetConstructorBase.h"

#include "AssetNameWidget.generated.h"

class IEditorDataStorageProvider;
class UScriptStruct;

namespace UE::Editor::DataStorage
{
	class FAssetNameWidgetSorter_NoSlash final : public TColumnSorterInterface<FColumnSorterInterface::ESortType::HybridSort, FAssetNameColumn>
	{
	public:
		virtual FText GetShortName() const override;

	protected:
		virtual int32 Compare(const FAssetNameColumn& Left, const FAssetNameColumn& Right) const override;
		virtual FPrefixInfo CalculatePrefix(const FAssetNameColumn& Column, uint32 ByteIndex) const override;
	};

	class FAssetNameWidgetSorter_WithSlash final : public TColumnSorterInterface<FColumnSorterInterface::ESortType::HybridSort, FAssetNameColumn>
	{
	public:
		virtual FText GetShortName() const override;

	protected:
		virtual int32 Compare(const FAssetNameColumn& Left, const FAssetNameColumn& Right) const override;
		virtual FPrefixInfo CalculatePrefix(const FAssetNameColumn& Column, uint32 ByteIndex) const override;
	};
}

USTRUCT()
struct FAssetNameWidgetConstructorBase : public FAssetDataWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FAssetNameWidgetConstructorBase();
	explicit FAssetNameWidgetConstructorBase(const UScriptStruct* InTypeInfo);
	~FAssetNameWidgetConstructorBase() override = default;

	TEDSASSETDATA_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

USTRUCT()
struct FAssetNameTooltipWidgetConstructor : public FAssetNameWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FAssetNameTooltipWidgetConstructor();
	~FAssetNameTooltipWidgetConstructor() override = default;

	virtual FName GetStyleName() const override;
};

USTRUCT()
struct FAssetNameWidgetConstructor : public FAssetNameWidgetConstructorBase
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FAssetNameWidgetConstructor();
	~FAssetNameWidgetConstructor() override = default;

	TEDSASSETDATA_API virtual TArray<TSharedPtr<const UE::Editor::DataStorage::FColumnSorterInterface>> ConstructColumnSorters(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

UCLASS()
class UAssetNameWidgetFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	virtual ~UAssetNameWidgetFactory() override = default;

	TEDSASSETDATA_API virtual void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
		UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};
