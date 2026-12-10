// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/OutlinerWorldLevelLabelWidget.h"

#include "Columns/TedsLevelInstanceColumns.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Columns/TypedElementLabelColumns.h"
#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OutlinerWorldLevelLabelWidget)

void UOutlinerWorldLevelLabelWidgetFactory::RegisterWidgetConstructors(
	UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	const RowHandle LabelPurpose = DataStorageUi.FindPurpose(
		IUiProvider::FPurposeInfo("SceneOutliner", "RowLabel", "Text").GeneratePurposeID());

	DataStorageUi.RegisterWidgetFactory<FOutlinerWorldLevelLabelWidgetConstructor>(
		LabelPurpose,
		TColumn<FTypedElementLabelColumn>() && (TColumn<FWorldTag>() || TColumn<FLevelTag>()));

	DataStorageUi.RegisterWidgetFactory<FOutlinerLevelInstanceLabelWidgetConstructor>(
		LabelPurpose, TColumn<FTypedElementLabelColumn>() && TColumn<FLevelInstanceTag>());
}

FOutlinerWorldLevelLabelWidgetConstructor::FOutlinerWorldLevelLabelWidgetConstructor()
	: Super(FOutlinerWorldLevelLabelWidgetConstructor::StaticStruct())
{
}

FOutlinerWorldLevelLabelWidgetConstructor::FOutlinerWorldLevelLabelWidgetConstructor(const UScriptStruct* InTypeInfo)
	: Super(InTypeInfo)
{
}

TSharedPtr<SWidget> FOutlinerWorldLevelLabelWidgetConstructor::CreateEditableWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	return CreateNonEditableWidget(DataStorage, DataStorageUi, TargetRow, WidgetRow, Arguments);
}

FOutlinerLevelInstanceLabelWidgetConstructor::FOutlinerLevelInstanceLabelWidgetConstructor()
	: Super(FOutlinerLevelInstanceLabelWidgetConstructor::StaticStruct())
{
}

FOutlinerLevelInstanceLabelWidgetConstructor::FOutlinerLevelInstanceLabelWidgetConstructor(const UScriptStruct* InTypeInfo)
	: Super(InTypeInfo)
{
}

TSharedPtr<SWidget> FOutlinerLevelInstanceLabelWidgetConstructor::CreateEditableWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;
	
	FAttributeBinder Binder(TargetRow, DataStorage);
	
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			CreateNonEditableWidget(DataStorage, DataStorageUi, TargetRow, WidgetRow, Arguments).ToSharedRef()
		]
		+ SHorizontalBox::Slot()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
				.Text(NSLOCTEXT("OutlinerLevelInstanceLabel", "LevelInstanceCurrentlyEditingLabel", " (Current)"))
				.ColorAndOpacity(Binder.BindData(&FLevelInstanceEditingColumn::EditMode, [](ILevelInstanceEditorModule::ELevelInstanceEditMode EditMode)
				{
					if (EditMode == ILevelInstanceEditorModule::ELevelInstanceEditMode::Original)
					{
						return FAppStyle::Get().GetSlateColor("Colors.AccentGreen");
					}
					if (EditMode == ILevelInstanceEditorModule::ELevelInstanceEditMode::Override)
					{
						return FAppStyle::Get().GetSlateColor("Colors.AccentBlue");
					}
					return FSlateColor::UseForeground();
				}))
				.Visibility(Binder.BindColumnsPresence(TColumn<FLevelInstanceEditingColumn>(), [](bool bIsCurrent)
				{
					return bIsCurrent ? EVisibility::Visible : EVisibility::Collapsed;
				}))
		];
}
