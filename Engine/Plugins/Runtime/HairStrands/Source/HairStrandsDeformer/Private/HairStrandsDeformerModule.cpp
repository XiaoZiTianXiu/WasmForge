// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusComputeDataInterface.h"
#include "Modules/ModuleManager.h"
#include "Modules/ModuleInterface.h"

/**
 *  FHairStrandsDeformerModule
 */
class FHairStrandsDeformerModule : public IModuleInterface
{
public:

	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface
};

void FHairStrandsDeformerModule::StartupModule()
{
	//UOptimusComputeDataInterface::RegisterAllTypes();
}

void FHairStrandsDeformerModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FHairStrandsDeformerModule, HairStrandsDeformer);
