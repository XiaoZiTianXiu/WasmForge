// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateIM.h"

#include "Misc/SlateIMLogging.h"
#include "Misc/SlateIMManager.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogSlateIM);

void FSlateIMModule::StartupModule()
{
	SlateIM::FSlateIMManager::Initialize();
}

void FSlateIMModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FSlateIMModule, SlateIM)
