// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma  once

#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_6
#include "CoreMinimal.h"
#include "AssetTypeCategories.h"
#endif // UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_6
#include "Modules/ModuleManager.h"
#include "Toolkits/IToolkitHost.h"
#include "Toolkits/AssetEditorToolkit.h"


class IMassNavigationEditor;

class FMassNavigationEditorModule : public IModuleInterface
{
public:
	// Begin IModuleInterface
	MASSNAVIGATIONEDITOR_API virtual void StartupModule() override;
	MASSNAVIGATIONEDITOR_API virtual void ShutdownModule() override;
	// End IModuleInterface

private:
};
