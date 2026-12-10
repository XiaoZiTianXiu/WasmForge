// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSandboxUIModule.h"

#include "EntryPoint/SandboxEntryPointManager.h"

namespace UE::FileSandboxUI
{
void FFileSandboxUIModule::StartupModule()
{
    EntryPoints = MakeUnique<FSandboxEntryPointManager>();
}

void FFileSandboxUIModule::ShutdownModule()
{
    EntryPoints.Reset();
}
}
    
IMPLEMENT_MODULE(UE::FileSandboxUI::FFileSandboxUIModule, FileSandboxUI)