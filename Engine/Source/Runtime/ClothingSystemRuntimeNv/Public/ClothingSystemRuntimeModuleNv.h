// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ClothingSimulationFactory.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SubclassOf.h"

namespace nv
{
	namespace cloth
	{
		class ClothMeshQuadifier;
		class Factory;
	}
}

class FClothingSystemRuntimeModuleNv : public IModuleInterface, public IClothingSimulationFactoryClassProvider
{

public:

	FClothingSystemRuntimeModuleNv();

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	nv::cloth::Factory* GetSoftwareFactory();
	nv::cloth::ClothMeshQuadifier* GetMeshQuadifier();

	// IClothingSimulationFactoryClassProvider Interface
	virtual TSubclassOf<UClothingSimulationFactory> GetClothingSimulationFactoryClass() const override;
	//////////////////////////////////////////////////////////////////////////

private:

};
