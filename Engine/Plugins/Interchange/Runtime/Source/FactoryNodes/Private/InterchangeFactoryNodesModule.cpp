// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeFactoryNodesModule.h"

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class FInterchangeFactoryNodesModule : public IInterchangeFactoryNodesModule
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE(FInterchangeFactoryNodesModule, InterchangeFactoryNodes)



void FInterchangeFactoryNodesModule::StartupModule()
{

}


void FInterchangeFactoryNodesModule::ShutdownModule()
{

}



