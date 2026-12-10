// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_AudioPropertiesBindings.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_AudioPropertiesBindings"

TConstArrayView<FAssetCategoryPath> UAssetDefinition_AudioPropertiesBindings::GetAssetCategories() const
{
	static const auto Categories = 
		{
			FAssetCategoryPath(EAssetCategoryPaths::Audio, 
			LOCTEXT("AssetAudioPropertiesBindingSubMenu", "Advanced"),
				FCategoryPath(LOCTEXT("AssetAudioPropertiesBindingSubMenuSection", "Properties"), ECategoryMenuType::Section))
		};
	return Categories;
}

#undef LOCTEXT_NAMESPACE
