// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "TedsAssetDataHelper.h"

#include "AssetDataWidgetConstructorBase.generated.h"

// Shared base for TedsAssetData cell widget constructors. Provides the default "Cell"
// style name and a plain value-row body. Tooltip variants override these.
USTRUCT()
struct FAssetDataWidgetConstructorBase : public FSimpleWidgetConstructor
{
	GENERATED_BODY()

public:
	TEDSASSETDATA_API FAssetDataWidgetConstructorBase();
	explicit FAssetDataWidgetConstructorBase(const UScriptStruct* InTypeInfo);
	~FAssetDataWidgetConstructorBase() override = default;

	TEDSASSETDATA_API virtual FName GetStyleName() const;

	TEDSASSETDATA_API virtual TSharedRef<SWidget> MakeBody(
		const FText& Label,
		const TAttribute<FText>& Value,
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::RowHandle WidgetRow) const;
};
