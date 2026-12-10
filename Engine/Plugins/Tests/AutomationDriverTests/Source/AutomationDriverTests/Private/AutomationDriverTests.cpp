// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutomationDriverTests.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FAutomationDriverTestsModule"

void FAutomationDriverTestsModule::StartupModule()
{
}

void FAutomationDriverTestsModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FAutomationDriverTestsModule, AutomationDriverTests)
