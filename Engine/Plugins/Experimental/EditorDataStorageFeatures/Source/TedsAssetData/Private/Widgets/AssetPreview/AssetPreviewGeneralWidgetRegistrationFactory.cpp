// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetPreviewGeneralWidgetRegistrationFactory.h"

#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetPreviewGeneralWidgetRegistrationFactory)

#define LOCTEXT_NAMESPACE "AssetPreviewGeneralWidgetRegistrationFactory"

void UAssetPreviewGeneralWidgetRegistrationFactory::RegisterWidgetPurposes(UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage;

	const IUiProvider::FPurposeInfo AssetPreviewPurpose = IUiProvider::FPurposeInfo(
		"AssetPreview", "Default", NAME_None,
		IUiProvider::EPurposeType::UniqueByNameAndColumn,
		LOCTEXT("GeneralAssetPreviewDefaultPurpose", "The default widget purpose for the AssetPreview."));

	DataStorageUi.RegisterWidgetPurpose(AssetPreviewPurpose);
}

#undef LOCTEXT_NAMESPACE
