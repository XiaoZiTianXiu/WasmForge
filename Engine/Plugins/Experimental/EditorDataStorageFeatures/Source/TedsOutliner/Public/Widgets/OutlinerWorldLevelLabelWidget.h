// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/OutlinerTextWidget.h"

#include "OutlinerWorldLevelLabelWidget.generated.h"

UCLASS()
class UOutlinerWorldLevelLabelWidgetFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	virtual ~UOutlinerWorldLevelLabelWidgetFactory() override = default;

	virtual void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
		UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};

USTRUCT()
struct FOutlinerWorldLevelLabelWidgetConstructor : public FOutlinerTextWidgetConstructor
{
	GENERATED_BODY()

public:
	TEDSOUTLINER_API FOutlinerWorldLevelLabelWidgetConstructor();
	TEDSOUTLINER_API FOutlinerWorldLevelLabelWidgetConstructor(const UScriptStruct* InTypeInfo);
	virtual ~FOutlinerWorldLevelLabelWidgetConstructor() override = default;

protected:
	TEDSOUTLINER_API virtual TSharedPtr<SWidget> CreateEditableWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

USTRUCT()
struct FOutlinerLevelInstanceLabelWidgetConstructor : public FOutlinerTextWidgetConstructor
{
	GENERATED_BODY()

public:
	TEDSOUTLINER_API FOutlinerLevelInstanceLabelWidgetConstructor();
	TEDSOUTLINER_API FOutlinerLevelInstanceLabelWidgetConstructor(const UScriptStruct* InTypeInfo);
	virtual ~FOutlinerLevelInstanceLabelWidgetConstructor() override = default;

protected:
	TEDSOUTLINER_API virtual TSharedPtr<SWidget> CreateEditableWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};
