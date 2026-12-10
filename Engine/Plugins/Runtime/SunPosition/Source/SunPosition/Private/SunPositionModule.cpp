// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SunPositionModule.h"
#include "Modules/ModuleManager.h"
#include "SunPositionPlacement.h"
#include "SunPositionStyle.h"

void FSunPositionModule::StartupModule()
{
	FSunPositionStyle::Initialize();
	FSunPositionPlacement::RegisterPlacement();
}

void FSunPositionModule::ShutdownModule()
{
	FSunPositionStyle::Shutdown();
}

IMPLEMENT_MODULE(FSunPositionModule, SunPosition)
