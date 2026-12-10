// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <CoreGlobals.h>
#include <HAL/LowLevelMemTracker.h>
#include <HAL/Platform.h>
#include <LaunchEngineLoop.h>
#include <Modules/ModuleManager.h>
#include <Misc/ScopeExit.h>

#include <RequiredProgramMainCPPInclude.h>

IMPLEMENT_APPLICATION(IasTool, "IasTool");

////////////////////////////////////////////////////////////////////////////////
namespace UE::IoStore::Tool {

int32 Main(int32, TCHAR*[]);

} // namespace UE::IoStore

////////////////////////////////////////////////////////////////////////////////
INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
	FTaskTagScope Scope(ETaskTag::EGameThread);

	if (int Ret = GEngineLoop.PreInit(ArgC, ArgV, TEXT("-stdout")); Ret != 0)
	{
		return Ret;
	}

	ON_SCOPE_EXIT {
		LLM(FLowLevelMemTracker::Get().UpdateStatsPerFrame());
		RequestEngineExit(TEXT("Exiting"));
		FEngineLoop::AppPreExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
		FEngineLoop::AppExit();
	};

	return UE::IoStore::Tool::Main(ArgC, ArgV);
}
