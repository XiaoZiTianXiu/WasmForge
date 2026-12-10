// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreamingBlueprintPrivate.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogPixelStreamingBlueprint);

class FPixelStreamingBlueprintModule : public IModuleInterface
{
public:
private:
	/** IModuleInterface implementation */
	void StartupModule() override {}
	void ShutdownModule() override {}
};

IMPLEMENT_MODULE(FPixelStreamingBlueprintModule, PixelStreamingBlueprint)
