// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DetailCategoryBuilder.h"

class FSoundBaseDetailsUtils
{
public:
	static void SortSoundCategories(const TMap<FName, IDetailCategoryBuilder*>& AllCategoryMap);
	static void SortSoundCategories(const TMap<FName, IDetailCategoryBuilder*>& AllCategoryMap, const TArray<FName> CategoryOrder);
};
