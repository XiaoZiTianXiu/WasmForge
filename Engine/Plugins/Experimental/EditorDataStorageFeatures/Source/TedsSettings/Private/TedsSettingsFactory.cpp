// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsSettingsFactory.h"

#include "TedsSettingsColumns.h"
#include "TedsSettingsWidgets.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TedsSettingsFactory)

void UTedsSettingsFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage, UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;

	RowHandle PurposeRow = DataStorageUi.FindPurpose(DataStorageUi.GetGeneralWidgetPurposeID());
	
	DataStorageUi.RegisterWidgetFactory<FSettingsContainerReferenceWidgetConstructor>(PurposeRow, TColumn<FSettingsContainerReferenceColumn>());
	DataStorageUi.RegisterWidgetFactory<FSettingsCategoryReferenceWidgetConstructor>(PurposeRow, TColumn<FSettingsCategoryReferenceColumn>());
	DataStorageUi.RegisterWidgetFactory<FSettingsSectionWidgetConstructor>(PurposeRow, TColumn<FSettingsSectionTag>());
}
