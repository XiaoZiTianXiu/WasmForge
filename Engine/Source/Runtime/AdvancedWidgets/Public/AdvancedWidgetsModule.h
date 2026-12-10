// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"


namespace UE::PropertyViewer
{
class FPropertyValueFactory;
}


/**
 * Advanced Widgets module
 */
class FAdvancedWidgetsModule : public IModuleInterface
{
public:
	static ADVANCEDWIDGETS_API FAdvancedWidgetsModule& GetModule();
	static ADVANCEDWIDGETS_API FAdvancedWidgetsModule* GetModulePtr();

	/**
	 * Called right after the plugin DLL has been loaded and the plugin object has been created
	 */
	ADVANCEDWIDGETS_API virtual void StartupModule();

	/**
	 * Called before the plugin is unloaded, right before the plugin object is destroyed.
	 */
	ADVANCEDWIDGETS_API virtual void ShutdownModule();

public:
	ADVANCEDWIDGETS_API UE::PropertyViewer::FPropertyValueFactory& GetPropertyValueFactory() const;

private:
	TUniquePtr<UE::PropertyViewer::FPropertyValueFactory> PropertyValueFactory;
};
