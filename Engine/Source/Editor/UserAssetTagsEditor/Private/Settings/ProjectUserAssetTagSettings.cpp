// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProjectUserAssetTagSettings.h"

TSet<FName> UProjectUserAssetTagSettings::GetProjectUserAssetTagsForClass(const UClass* Class) const
{
	FSoftClassPath ClassPath(Class);
	if(UserAssetTagsPerType.Contains(ClassPath))
	{
		return UserAssetTagsPerType[ClassPath].FavoriteUserAssetTags;
	}

	return {};
}

FName UProjectUserAssetTagSettings::GetCategoryName() const
{
	return NAME_Editor;
}
