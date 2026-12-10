// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/ExportedTextWidget.h"

#include "EditableCellWidget.generated.h"

#define UE_API TEDSUI_API

/**
 * This widget can be used to display a cell that can be edited inline, or if the data can't be edited inline falls back to displaying the read-only exported text.  
 * Right now this only works on columns that contain a single property that can be edited cleanly inline from within a cell, like "Vec3" or "float"
 * There is also some extra setup required: 
 * 1. The IsEditable metadata flag needs to be set (FColumnMetaData::EFlags::IsMutable) 
 * 2. Right now we are using the FPropertyEditorModule under the hood. This expects the single property in the column to be marked as EditAnywhere or similar else it will fail.   
 */
USTRUCT()
struct FEditableCellWidgetConstructor : public FExportedTextWidgetConstructor
{
	GENERATED_BODY()

public:
	UE_API FEditableCellWidgetConstructor();
	virtual ~FEditableCellWidgetConstructor() override = default;

	UE_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

#undef UE_API