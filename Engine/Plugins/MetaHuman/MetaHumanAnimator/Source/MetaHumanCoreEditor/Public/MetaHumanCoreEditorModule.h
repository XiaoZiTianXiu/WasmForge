// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "Misc/AssetCategoryPath.h"

class IMetaHumanCoreEditorModule
	: public IModuleInterface
{
public:
	virtual TConstArrayView<FAssetCategoryPath> GetMetaHumanAssetCategoryPath() const = 0;
	virtual TConstArrayView<FAssetCategoryPath> GetMetaHumanAdvancedAssetCategoryPath() const = 0;
};
