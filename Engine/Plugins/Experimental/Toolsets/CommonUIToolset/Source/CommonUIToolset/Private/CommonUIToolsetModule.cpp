// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIToolsetModule.h"
#include "CommonUIToolset.h"
#include "CoreGlobals.h" // IsEngineStartupModuleLoadingComplete
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

DEFINE_LOG_CATEGORY(LogCommonUIToolset);

void FCommonUIToolsetModule::StartupModule()
{
	if (IsEngineStartupModuleLoadingComplete())
	{
		RegisterToolset();
	}
	else
	{
		FCoreDelegates::OnAllModuleLoadingPhasesComplete.AddRaw(
			this, &FCommonUIToolsetModule::OnAllModuleLoadingPhasesComplete);
	}
	FCoreDelegates::OnPreExit.AddRaw(this, &FCommonUIToolsetModule::OnPreExit);
}

void FCommonUIToolsetModule::ShutdownModule()
{
	UnregisterToolset();
	FCoreDelegates::OnAllModuleLoadingPhasesComplete.RemoveAll(this);
	FCoreDelegates::OnPreExit.RemoveAll(this);
}

void FCommonUIToolsetModule::OnAllModuleLoadingPhasesComplete()
{
	RegisterToolset();
}

void FCommonUIToolsetModule::RegisterToolset()
{
	if (!bToolsetRegistered)
	{
		UToolsetRegistry::RegisterToolsetClass(UCommonUIToolset::StaticClass());
		bToolsetRegistered = true;
	}
}

void FCommonUIToolsetModule::UnregisterToolset()
{
	if (bToolsetRegistered)
	{
		UToolsetRegistry::UnregisterToolsetClass(UCommonUIToolset::StaticClass());
		bToolsetRegistered = false;
	}
}

void FCommonUIToolsetModule::OnPreExit()
{
	UnregisterToolset();
}

IMPLEMENT_MODULE(FCommonUIToolsetModule, CommonUIToolset)
