// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ClothingAssetFactoryInterface.h"
#include "Modules/ModuleInterface.h"
#include "SimulationEditorExtenderNv.h"

class UClothingAssetFactoryBase;

class FClothingSystemEditorModule : public IModuleInterface, public IClothingAssetFactoryProvider
{

public:

	FClothingSystemEditorModule();

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	virtual UClothingAssetFactoryBase* GetFactory() override;

private:

};
