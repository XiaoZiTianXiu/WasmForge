// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ShellToolset.h"
#include "ShellToolsetProcess.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

class FShellToolsetModule : public IModuleInterface
{
public:
	virtual bool SupportsDynamicReloading() override { return false; }

	virtual void StartupModule() override
	{
		UE::ShellToolset::InitializeAsyncExecution();
		// Exit-time UObject purge runs before module shutdown, so executions must stop during pre-exit.
		OnPreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&UE::ShellToolset::ShutdownAsyncExecution);
		UToolsetRegistry::RegisterToolsetClass(UShellToolset::StaticClass());
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::OnPreExit.Remove(OnPreExitHandle);
		OnPreExitHandle.Reset();
		UToolsetRegistry::UnregisterToolsetClass(UShellToolset::StaticClass());
		UE::ShellToolset::ShutdownAsyncExecution();
	}

private:
	FDelegateHandle OnPreExitHandle;
};

IMPLEMENT_MODULE(FShellToolsetModule, ShellToolset)
