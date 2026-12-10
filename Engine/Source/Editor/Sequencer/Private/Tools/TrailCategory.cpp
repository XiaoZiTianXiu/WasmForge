// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/TrailCategory.h"

ETrailCategory FTrailCategoryRegistry::VisibleCategories = ETrailCategory::None;

void FTrailCategoryRegistry::SetCategoryVisible(ETrailCategory Category, bool bVisible)
{
	if (bVisible)
	{
		VisibleCategories |= Category;
	}
	else
	{
		VisibleCategories &= ~Category;
	}
}

bool FTrailCategoryRegistry::IsCategoryVisible(ETrailCategory Category)
{
	return EnumHasAnyFlags(VisibleCategories, Category);
}

ETrailCategory FTrailCategoryRegistry::GetVisibleCategories()
{
	return VisibleCategories;
}
