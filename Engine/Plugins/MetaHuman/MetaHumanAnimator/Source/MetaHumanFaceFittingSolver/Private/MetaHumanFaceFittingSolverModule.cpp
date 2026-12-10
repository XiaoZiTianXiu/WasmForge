// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "MetaHumanFaceFittingSolverStyle.h"

class FMetaHumanFaceFittingSolverModule
	: public IModuleInterface
{
public:

	//~ IModuleInterface interface
	virtual void StartupModule() override
	{
		FMetaHumanFaceFittingSolverStyle::Register();
	}

	virtual void ShutdownModule() override
	{
		FMetaHumanFaceFittingSolverStyle::Unregister();
	}
};

IMPLEMENT_MODULE(FMetaHumanFaceFittingSolverModule, MetaHumanFaceFittingSolver)
