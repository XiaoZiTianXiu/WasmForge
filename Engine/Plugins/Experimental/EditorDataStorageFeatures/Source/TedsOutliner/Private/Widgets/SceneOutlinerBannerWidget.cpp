// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SceneOutlinerBannerWidget.h"

#include "Editor.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Engine/World.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "WorldPartition/IWorldPartitionEditorModule.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SceneOutlinerBannerWidget)

#define LOCTEXT_NAMESPACE "SceneOutlinerBannerWidget"

//
// SRepairErrorsBannerWidget
//

void SRepairErrorsBannerWidget::Construct(const FArguments& InArgs)
{
	DataStorage = InArgs._DataStorage;
	OutlinerRow = InArgs._OutlinerRow;
	WorldPartitionEditorModule = FModuleManager::GetModulePtr<IWorldPartitionEditorModule>("WorldPartitionEditor");

	// Re-evaluate when the editor's level actor list changes (map open, world swap, etc.) FTedsSceneOutlinerWorldFilter is constructed 
	// in FTedsSceneOutlinerWidgetConstructor before the banner widget is, so it registers on the delegate after the WorldFilter.
	if (GEditor)
	{
		LevelActorListChangedHandle = GEditor->OnLevelActorListChanged().AddRaw(this, &SRepairErrorsBannerWidget::RefreshCachedWorld);
	}
	RefreshCachedWorld();

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SMultiLineEditableTextBox)
				.IsReadOnly(true)
				.Visibility(this, &SRepairErrorsBannerWidget::GetBannerVisibility)
				.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
				.BackgroundColor(FAppStyle::GetColor("ErrorReporting.WarningBackgroundColor"))
				.Text(this, &SRepairErrorsBannerWidget::GetErrorsText)
				.AutoWrapText(true)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SButton)
				.Visibility(this, &SRepairErrorsBannerWidget::GetBannerVisibility)
				.HAlign(HAlign_Center)
				.Text(LOCTEXT("SceneOutlinerRepairErrors", "Repair Errors"))
				.OnClicked(this, &SRepairErrorsBannerWidget::OnRepairClicked)
		]
	];
}

SRepairErrorsBannerWidget::~SRepairErrorsBannerWidget()
{
	if (GEditor && LevelActorListChangedHandle.IsValid())
	{
		GEditor->OnLevelActorListChanged().Remove(LevelActorListChangedHandle);
	}
}

void SRepairErrorsBannerWidget::RefreshCachedWorld()
{
	using namespace UE::Editor::DataStorage;

	if (DataStorage && DataStorage->IsRowAvailable(OutlinerRow))
	{
		if (const FTypedElementWorldColumn* WorldColumn = DataStorage->GetColumn<FTypedElementWorldColumn>(OutlinerRow))
		{
			CachedWorld = WorldColumn->World;
			return;
		}
	}
	// Fallback if the column isn't on the row or the row isn't available anymore
	CachedWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
}

bool SRepairErrorsBannerWidget::HasErrors() const
{
	if (UWorld* World = GetValidPartitionedWorld())
	{
		return WorldPartitionEditorModule->HasErrors(World);
	}
	return false;
}

FText SRepairErrorsBannerWidget::GetErrorsText() const
{
	return LOCTEXT("WorldHasInvalidActorFiles", "The world contains invalid actor files. Click the Repair button to repair them.");
}

void SRepairErrorsBannerWidget::RepairErrors()
{
	if (UWorld* World = GetValidPartitionedWorld())
	{
		WorldPartitionEditorModule->RepairErrors(World);
	}
}

UWorld* SRepairErrorsBannerWidget::GetValidPartitionedWorld() const
{
	if (WorldPartitionEditorModule)
	{
		if (UWorld* World = CachedWorld.Get(); World && !World->IsGameWorld() && World->IsPartitionedWorld())
		{
			return World;
		}
	}
	return nullptr;
}

EVisibility SRepairErrorsBannerWidget::GetBannerVisibility() const
{
	return HasErrors() ? EVisibility::Visible : EVisibility::Collapsed;
}

FReply SRepairErrorsBannerWidget::OnRepairClicked()
{
	RepairErrors();
	return FReply::Handled();
}

//
// UOutlinerRepairErrorsBannerWidgetFactory
//

void UOutlinerRepairErrorsBannerWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage;

	DataStorageUi.RegisterWidgetFactory<FOutlinerRepairErrorsBannerWidgetConstructor>(DataStorageUi.FindPurpose(
		IUiProvider::FPurposeInfo("SceneOutliner", "Banner", NAME_None).GeneratePurposeID()));
}

FOutlinerRepairErrorsBannerWidgetConstructor::FOutlinerRepairErrorsBannerWidgetConstructor()
	: FSimpleWidgetConstructor(StaticStruct())
{
}

TSharedPtr<SWidget> FOutlinerRepairErrorsBannerWidgetConstructor::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	return SNew(SRepairErrorsBannerWidget)
		.DataStorage(DataStorage)
		.OutlinerRow(TargetRow);
}

#undef LOCTEXT_NAMESPACE
