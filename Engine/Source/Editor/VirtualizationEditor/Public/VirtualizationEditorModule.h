// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class SWidget;
class SDockTab;
class FSpawnTabArgs;

/**
 * The module holding all of the UI related pieces for the Virtualization module
 */
class FVirtualizationEditorModule : public IModuleInterface
{
private:

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	void ShowVirtualAssetsStatisticsTab();

	TSharedPtr<SWidget> CreateVirtualAssetsStatisticsDialog();
	TSharedRef<SDockTab> CreateVirtualAssetsStatisticsTab(const FSpawnTabArgs& Args);

	TWeakPtr<SDockTab> VirtualAssetsStatisticsTab;
};
