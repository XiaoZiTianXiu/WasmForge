// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Widgets/Docking/SDockTab.h"

class STerminal;

class FTerminalModule : public IModuleInterface
{
public:

	virtual void StartupModule() override;

	virtual void ShutdownModule() override;

private:

	TSharedRef<SDockTab> SpawnTerminalTab(const FSpawnTabArgs& SpawnTabArgs);

	/** Returns false (vetoes close) if any STerminal is producing output and the user declines to close. */
	bool HandleCanCloseEditor();

	FDelegateHandle CanCloseEditorHandle;
};
