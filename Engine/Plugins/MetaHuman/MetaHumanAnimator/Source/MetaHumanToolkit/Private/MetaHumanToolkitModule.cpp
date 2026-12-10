// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "MetaHumanToolkitStyle.h"
#include "MetaHumanToolkitCommands.h"

class FMetaHumanToolkitModule
	: public IModuleInterface
{
public:

	//~Begin IModuleInterface interface
	virtual void StartupModule() override
	{
		FMetaHumanToolkitCommands::Register();
		FMetaHumanToolkitStyle::Register();
	}

	virtual void ShutdownModule() override
	{
		FMetaHumanToolkitStyle::Unregister();
		FMetaHumanToolkitCommands::Unregister();
	}
	//~End IModuleInterface interface
};

IMPLEMENT_MODULE(FMetaHumanToolkitModule, MetaHumanToolkit)