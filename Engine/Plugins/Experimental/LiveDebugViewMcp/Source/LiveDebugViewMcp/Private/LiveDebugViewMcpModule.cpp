// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolTool.h"
#include "LiveDebugViewLog.h"
#include "LiveDebugViewMcpTools.h"
#include "LiveDebugViewSubsystem.h"
#include "ModelContextProtocolServer.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

namespace UE::LiveDebugView::Mcp::Private
{

bool IsMcpServerRunning()
{
	IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get();
	const FModelContextProtocolServer* Server = McpModule != nullptr ? McpModule->GetServer() : nullptr;
	return Server != nullptr && Server->IsRunning();
}

} // namespace UE::LiveDebugView::Mcp::Private

/**
 * Serves Live Debug View as tools on the engine's MCP server. Loads at PostEngineInit: in cooked builds a Default-phase
 * module can start before the MCP module is ready, and its tools never register.
 */
class FLiveDebugViewMcpModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		IModelContextProtocolModule* McpModule = FModuleManager::LoadModulePtr<IModelContextProtocolModule>(TEXT("ModelContextProtocol"));
		if (McpModule == nullptr)
		{
			UE_LOGF(LogLiveDebugView, Warning, "ModelContextProtocol module isn't available; Live Debug View MCP tools are not registered");
			return;
		}

		AddTools(*McpModule);
		NotifyToolsChanged(*McpModule);
		UE_LOGF(LogLiveDebugView, Log, "Registered %d Live Debug View MCP tools", Tools.Num());
		// RefreshTools releases every registered tool and asks providers to add theirs again.
		RefreshToolsHandle = McpModule->OnRefreshTools().AddRaw(this, &FLiveDebugViewMcpModule::OnRefreshTools);
		GatherInstructionsHandle = McpModule->OnGatherInstructions().AddStatic(&FLiveDebugViewMcpModule::GatherInstructions);
		ULiveDebugViewSubsystem::OnIsAgentTransportServing().BindStatic(&UE::LiveDebugView::Mcp::Private::IsMcpServerRunning);
	}

	virtual void ShutdownModule() override
	{
		ULiveDebugViewSubsystem::OnIsAgentTransportServing().Unbind();

		// The MCP server can keep a tool alive past this module; its tickers and callbacks must not outlive the code.
		UE::LiveDebugView::Mcp::CancelPendingCalls();

		if (IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get())
		{
			McpModule->OnRefreshTools().Remove(RefreshToolsHandle);
			McpModule->OnGatherInstructions().Remove(GatherInstructionsHandle);
			for (const TSharedRef<IModelContextProtocolTool>& Tool : Tools)
			{
				McpModule->RemoveTool(Tool);
			}
			NotifyToolsChanged(*McpModule);
		}
		Tools.Reset();
	}

private:
	void AddTools(IModelContextProtocolModule& McpModule)
	{
		Tools = UE::LiveDebugView::Mcp::MakeTools();
		for (const TSharedRef<IModelContextProtocolTool>& Tool : Tools)
		{
			McpModule.AddTool(Tool);
		}
	}

	/** AddTool and RemoveTool don't tell connected clients; RefreshTools does, so only direct changes need this. */
	static void NotifyToolsChanged(IModelContextProtocolModule& McpModule)
	{
		if (FModelContextProtocolServer* Server = McpModule.GetServer())
		{
			Server->ScheduleToolsListChangedBroadcast();
		}
	}

	void OnRefreshTools()
	{
		if (IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get())
		{
			AddTools(*McpModule);
		}
	}

	static void GatherInstructions(TArray<FString>& OutInstructions)
	{
		OutInstructions.Add(UE::LiveDebugView::Mcp::GetInstructions());
	}

	TArray<TSharedRef<IModelContextProtocolTool>> Tools;
	FDelegateHandle RefreshToolsHandle;
	FDelegateHandle GatherInstructionsHandle;
};

IMPLEMENT_MODULE(FLiveDebugViewMcpModule, LiveDebugViewMcp);
