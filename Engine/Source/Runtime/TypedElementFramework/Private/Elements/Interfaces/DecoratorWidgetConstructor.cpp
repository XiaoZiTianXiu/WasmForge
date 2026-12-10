// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Interfaces/DecoratorWidgetConstructor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DecoratorWidgetConstructor)

FTedsDecoratorWidgetConstructor::FTedsDecoratorWidgetConstructor(const UScriptStruct* InTypeInfo)
	: FTedsWidgetConstructorBase(InTypeInfo)
{
}

TSharedPtr<SWidget> FTedsDecoratorWidgetConstructor::CreateDecoratorWidget(TSharedPtr<SWidget> InChildWidget,
	UE::Editor::DataStorage::ICoreProvider* DataStorage, UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle DataRow, UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	return nullptr;
}
