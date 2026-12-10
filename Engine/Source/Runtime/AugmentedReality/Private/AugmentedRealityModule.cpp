// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AugmentedRealityModule.h"
#include "Modules/ModuleManager.h"

class FAugmentedRealityModule : public IModuleInterface
{
};

IMPLEMENT_MODULE(FAugmentedRealityModule, AugmentedReality);

DEFINE_LOG_CATEGORY(LogAR);
