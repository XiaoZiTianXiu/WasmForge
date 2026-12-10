// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AgentPluginToolset.h"
#include "AgentPluginToolsetAsync.h"
#include "AgentPluginToolsetLog.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

DEFINE_LOG_CATEGORY(LogAgentPluginToolset);

namespace UE::AgentPluginToolset::Private
{
	class FModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override
		{
			InitializeTrackedAsyncWork();
			// Module shutdown runs after exit-time UObject purge; discovery must drain before it.
			OnPreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&ShutdownTrackedAsyncWork);
			UToolsetRegistry::RegisterToolsetClass(UAgentPluginToolset::StaticClass());
		}

		virtual void ShutdownModule() override
		{
			FCoreDelegates::OnPreExit.Remove(OnPreExitHandle);
			OnPreExitHandle.Reset();
			UToolsetRegistry::UnregisterToolsetClass(UAgentPluginToolset::StaticClass());
			ShutdownTrackedAsyncWork();
		}

	private:
		FDelegateHandle OnPreExitHandle;
	};
}

IMPLEMENT_MODULE(UE::AgentPluginToolset::Private::FModule, AgentPluginToolset)
