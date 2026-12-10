// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetTooltip/AssetTooltipWidgetRegistrationFactory.h"

#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Internationalization/Internationalization.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetTooltipWidgetRegistrationFactory)

#define LOCTEXT_NAMESPACE "AssetTooltipWidgetRegistrationFactory"


void UAssetTooltipWidgetRegistrationFactory::RegisterWidgetPurposes(UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage;

	DataStorageUi.RegisterWidgetPurpose(
		IUiProvider::FPurposeInfo("General", "Cell", "Tooltip",
			IUiProvider::EPurposeType::UniqueByNameAndColumn,
			LOCTEXT("ContentBrowserAssetDataTooltipPurpose", "General purpose tooltip"),
			DataStorageUi.GetGeneralWidgetPurposeID()));
}

#undef LOCTEXT_NAMESPACE
