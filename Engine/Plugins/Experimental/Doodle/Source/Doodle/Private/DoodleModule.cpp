// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleModule.h"
#include "DoodleLog.h"
#include "DoodleSceneProviderRegistry.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogDoodle);

namespace UE::Doodle
{

void FDoodleModule::ShutdownModule()
{
	FSceneProviderRegistry::TearDown();
}

} // UE::Doodle

IMPLEMENT_MODULE(UE::Doodle::FDoodleModule, Doodle);
