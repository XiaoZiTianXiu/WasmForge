// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelessToolsModule.h"

#include "ModelessToolsStyle.h"
#include "Modules/ModuleManager.h"

void FModelessToolsModule::StartupModule()
{
	FModelessToolsStyle::Initialize();
}

void FModelessToolsModule::ShutdownModule()
{
	FModelessToolsStyle::Shutdown();
}

IMPLEMENT_MODULE(FModelessToolsModule, ModelessTools)
