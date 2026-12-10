// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetDataWidgetConstructorBase.h"

#include "TedsAssetDataHelper.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDataWidgetConstructorBase)

FAssetDataWidgetConstructorBase::FAssetDataWidgetConstructorBase()
	: FAssetDataWidgetConstructorBase(StaticStruct())
{
}

FAssetDataWidgetConstructorBase::FAssetDataWidgetConstructorBase(const UScriptStruct* InTypeInfo)
	: FSimpleWidgetConstructor(InTypeInfo)
{
}

FName FAssetDataWidgetConstructorBase::GetStyleName() const
{
	static const FName Cell("Cell");
	return Cell;
}

TSharedRef<SWidget> FAssetDataWidgetConstructorBase::MakeBody(
	const FText& Label,
	const TAttribute<FText>& Value,
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::RowHandle WidgetRow) const
{
	return TedsAssetDataHelper::MakeValueRow(Value, GetStyleName());
}
