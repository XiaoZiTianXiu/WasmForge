// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"


#include "DMXPixelMappingPinFactory.h"

class FDMXPixelMappingBlueprintGraphModule 
	: public IModuleInterface
{
public:
	//~ Begin IModuleInterface implementation
	virtual void StartupModule() override
	{
		PixelMappingPinFactory = MakeShared<FDMXPixelMappingPinFactory>();
		FEdGraphUtilities::RegisterVisualPinFactory(PixelMappingPinFactory);
	}

	virtual void ShutdownModule() override
	{
		FEdGraphUtilities::UnregisterVisualPinFactory(PixelMappingPinFactory);
	}
	//~ End IModuleInterface implementation

private:
	TSharedPtr<FDMXPixelMappingPinFactory> PixelMappingPinFactory;
};

IMPLEMENT_MODULE(FDMXPixelMappingBlueprintGraphModule, DMXPixelMappingBlueprintGraph);
