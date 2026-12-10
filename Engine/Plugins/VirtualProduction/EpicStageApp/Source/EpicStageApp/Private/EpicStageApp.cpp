// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EpicStageApp.h"
#include "IWebRemoteControlModule.h"

IMPLEMENT_MODULE(FEpicStageAppModule, EpicStageApp);

void FEpicStageAppModule::StartupModule()
{
	IWebRemoteControlModule& WebRemoteControl = FModuleManager::LoadModuleChecked<IWebRemoteControlModule>("WebRemoteControl");
	RouteHandler.RegisterRoutes(WebRemoteControl);

	if (!IsRunningCommandlet())
	{
		if (WebRemoteControl.IsWebSocketServerRunning())
		{
			StageAppBeaconReceiver.Startup();
		}
		else
		{
			// Wait for the WebSocket server to start
			WebSocketServerStartedDelegate = WebRemoteControl.OnWebSocketServerStarted().AddLambda([this](uint32)
			{
				StageAppBeaconReceiver.Startup();
			});
		}
	}
}

void FEpicStageAppModule::ShutdownModule()
{
	if (IWebRemoteControlModule* WebRemoteControl = FModuleManager::GetModulePtr<IWebRemoteControlModule>("WebRemoteControl"))
	{
		RouteHandler.UnregisterRoutes(*WebRemoteControl);

		if (WebSocketServerStartedDelegate.IsValid())
		{
			WebRemoteControl->OnWebSocketServerStarted().Remove(WebSocketServerStartedDelegate);
		}
	}

	StageAppBeaconReceiver.Shutdown();
}
