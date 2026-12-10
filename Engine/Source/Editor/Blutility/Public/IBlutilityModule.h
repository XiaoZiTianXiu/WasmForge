// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "AssetTypeCategories.h"

struct FAssetCategoryPath;
class UBlueprint;

/**
 * The public interface of BlutilityModule
 */
class IBlutilityModule : public IModuleInterface
{
public:

	/** Returns if the blueprint is an editor utility blueprint or widget */
	virtual bool IsEditorUtilityBlueprint( const UBlueprint* Blueprint ) const = 0;

	/** Global Find Results workspace menu item */
	virtual TSharedPtr<class FWorkspaceItem> GetMenuGroup() const = 0;

	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const = 0;

	virtual void AddLoadedScriptUI(class UEditorUtilityWidgetBlueprint* InBlueprint) = 0;

	virtual void RemoveLoadedScriptUI(class UEditorUtilityWidgetBlueprint* InBlueprint) = 0;
};

