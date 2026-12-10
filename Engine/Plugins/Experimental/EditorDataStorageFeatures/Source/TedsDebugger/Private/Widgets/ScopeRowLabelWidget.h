// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"

#include "ScopeRowLabelWidget.generated.h"

/**
 * Widget constructor for scope hierarchy rows that shows the FTypedElementLabelColumn
 * text when available, falling back to the stringified RowHandle. When a label is shown,
 * the tooltip displays the RowHandle for debugging.
 */
USTRUCT()
struct FScopeRowLabelWidgetConstructor : public FSimpleWidgetConstructor
{
	GENERATED_BODY()

public:
	FScopeRowLabelWidgetConstructor();
	~FScopeRowLabelWidgetConstructor() override = default;

	TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};
