// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "Logging/LogMacros.h"
#include "Modules/ModuleInterface.h"

DECLARE_LOG_CATEGORY_EXTERN(LogStageMonitorEditor, Log, All);

class FStageMonitorEditorModule : public IModuleInterface
{
public:	

	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~End IModuleInterface

private:
	/** Registers detail customization for stage monitoring types */
	void RegisterCustomizations();
	
	/** Unregisters registered customizations */
	void UnregisterCustomizations();
};
