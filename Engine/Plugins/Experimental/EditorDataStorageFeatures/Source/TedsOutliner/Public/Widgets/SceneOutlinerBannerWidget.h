// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Widgets/SCompoundWidget.h"

#include "SceneOutlinerBannerWidget.generated.h"

#define UE_API TEDSOUTLINER_API

class IWorldPartitionEditorModule;
class UWorld;

/**
 * Banner widget that mirrors the legacy SceneOutliner "Repair Errors" from FActorBrowsingMode::HasErrors / GetErrorsText / RepairErrors
 */
class SRepairErrorsBannerWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRepairErrorsBannerWidget)
		: _DataStorage(nullptr)
		, _OutlinerRow(UE::Editor::DataStorage::InvalidRowHandle)
		{}

		/** TEDS core provider used to look up the outliner row's world column */
		SLATE_ARGUMENT(UE::Editor::DataStorage::ICoreProvider*, DataStorage)

		/** The row handle representing the Outliner this widget is in */
		SLATE_ARGUMENT(UE::Editor::DataStorage::RowHandle, OutlinerRow)

	SLATE_END_ARGS()

	TEDSOUTLINER_API void Construct(const FArguments& InArgs);
	TEDSOUTLINER_API virtual ~SRepairErrorsBannerWidget() override;

private:
	bool HasErrors() const;
	FText GetErrorsText() const;
	void RepairErrors();

	UWorld* GetValidPartitionedWorld() const;
	EVisibility GetBannerVisibility() const;
	FReply OnRepairClicked();

	/** Re-read the outliner row's world column and refresh the cached world */
	void RefreshCachedWorld();

	IWorldPartitionEditorModule* WorldPartitionEditorModule = nullptr;
	UE::Editor::DataStorage::ICoreProvider* DataStorage = nullptr;
	UE::Editor::DataStorage::RowHandle OutlinerRow = UE::Editor::DataStorage::InvalidRowHandle;

	TWeakObjectPtr<UWorld> CachedWorld;
	FDelegateHandle LevelActorListChangedHandle;
};

/**
 * Registers FOutlinerRepairErrorsBannerWidgetConstructor under the "SceneOutliner.TopBanner" purpose.
 * Self-contained: the widget queries the world's WorldPartition editor module directly, so no Mode override is required.
 */
UCLASS()
class UOutlinerRepairErrorsBannerWidgetFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UOutlinerRepairErrorsBannerWidgetFactory() override = default;

	void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
		UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};

USTRUCT()
struct FOutlinerRepairErrorsBannerWidgetConstructor : public FSimpleWidgetConstructor
{
	GENERATED_BODY()

public:
	UE_API FOutlinerRepairErrorsBannerWidgetConstructor();
	~FOutlinerRepairErrorsBannerWidgetConstructor() override = default;

	UE_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

#undef UE_API
