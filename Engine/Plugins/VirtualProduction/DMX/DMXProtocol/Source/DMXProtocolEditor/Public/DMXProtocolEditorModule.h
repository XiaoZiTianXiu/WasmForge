// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

/** Implements the DMXProtocolEditor Module  */
class DMXPROTOCOLEDITOR_API FDMXProtocolEditorModule 
	: public IModuleInterface
{
public:
	//~ Begin IModuleInterface implementation
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface implementation

	/** Get the instance of this module. */
	static FDMXProtocolEditorModule& Get();

private:
	/** Registers details customizations */
	void RegisterDetailsCustomizations();

	/** Unregisters details customizations */
	void UnregisterDetailsCustomizations();
};
