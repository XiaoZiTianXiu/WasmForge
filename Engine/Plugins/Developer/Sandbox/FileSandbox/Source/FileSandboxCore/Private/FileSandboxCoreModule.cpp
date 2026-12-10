// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSandboxCoreModule.h"

#include "Misc/CoreDelegates.h"
#include "Repository/NaiveSandboxRepository.h"
#include "Utils/CommandLineUtils.h"
#include "Utils/SandboxDirectoryUtils.h"

#if UE_SANDBOX_WITH_DIRECTORY_WATCHER
#include "Repository/WatchedSandboxRepository.h"
#endif

namespace UE::FileSandboxCore
{
void FFileSandboxCoreModule::StartupModule()
{
	SandboxManager = MakeUnique<FSandboxManager>();
	
#if UE_SANDBOX_WITH_DIRECTORY_WATCHER
	DefaultRepository = MakeUnique<FWatchedSandboxRepository>(GetBaseSandboxDirectory(), *SandboxManager);
#else
	DefaultRepository = MakeUnique<FNaiveSandboxRepository>(GetBaseSandboxDirectory(), *SandboxManager);
#endif
	
	RegisterStartupCommandLineDelegate();
}

void FFileSandboxCoreModule::ShutdownModule()
{
	DefaultRepository.Reset();
	SandboxManager.Reset();
}
}

IMPLEMENT_MODULE(UE::FileSandboxCore::FFileSandboxCoreModule, FileSandboxCore);

