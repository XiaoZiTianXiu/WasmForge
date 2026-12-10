// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/UniquePtr.h"

class FSharedMemoryMediaInitializerFeature;


class FSharedMemoryMediaEditorModule
	: public IModuleInterface
{
public:
	
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

private:

	/** Registers modular features for external modules */
	void RegisterModularFeatures();

	/** Unregisters modular features */
	void UnregisterModularFeatures();

private:

	/** MediaInitializer modular feature instance */
	TUniquePtr<FSharedMemoryMediaInitializerFeature> MediaInitializer;
};
