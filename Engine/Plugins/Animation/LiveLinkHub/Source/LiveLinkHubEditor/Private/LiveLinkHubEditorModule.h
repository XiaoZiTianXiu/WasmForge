// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Editor.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleInterface.h"

/**
 * Editor module responsible for creating the hub's status bar.
 */
class FLiveLinkHubEditorModule : public IModuleInterface
{

public:
	//~ Begin IModuleInterface interface
	virtual void StartupModule();

	virtual void ShutdownModule();
	//~ End IModuleInterface interface

private:
	/** Callback used to register the livelink hub status bar. */
	void OnPostEngineInit();

	/** Extend the editor's bottom status bar to add the livelink hub widget. */
	void RegisterLiveLinkHubStatusBar();

	/** Unregister our tool menu customization. */
	void UnregisterLiveLinkHubStatusBar();

	/** Path to livelink hub. */
	FString LiveLinkHubExecutablePath;
};
