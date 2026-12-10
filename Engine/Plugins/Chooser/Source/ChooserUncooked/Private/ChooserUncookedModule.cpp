// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserUncookedModule.h"
#include "Modules/ModuleManager.h"

namespace UE::Chooser
{

void FChooserUncookedModule::StartupModule()
{
}

void FChooserUncookedModule::ShutdownModule()
{
}

}

IMPLEMENT_MODULE(UE::Chooser::FChooserUncookedModule, ChooserUncooked);