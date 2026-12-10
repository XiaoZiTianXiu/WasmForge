// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#include "Toolkits/AssetEditorToolkit.h"

class FExtensibilityManager;

class FFractureEditorModule : public IModuleInterface
{

  public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Extensibility Manager for Adding Fracture Tools **/
	virtual TSharedPtr<FExtensibilityManager> GetToolBarExtensibilityManager() const;

  private:
	TSharedPtr<FExtensibilityManager> ToolBarExtensibilityManager;
};
