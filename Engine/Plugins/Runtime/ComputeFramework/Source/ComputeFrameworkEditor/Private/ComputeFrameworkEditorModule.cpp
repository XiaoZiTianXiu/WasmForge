// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComputeFramework/ComputeFrameworkEditorModule.h"

#include "ComputeFramework/ComputeFrameworkCompilationTick.h"
#include "Modules/ModuleManager.h"

void FComputeFrameworkEditorModule::StartupModule()
{
	TickObject = MakeUnique<FComputeFrameworkCompilationTick>();
}

void FComputeFrameworkEditorModule::ShutdownModule()
{
	TickObject = nullptr;
}

IMPLEMENT_MODULE(FComputeFrameworkEditorModule, ComputeFrameworkEditor)
