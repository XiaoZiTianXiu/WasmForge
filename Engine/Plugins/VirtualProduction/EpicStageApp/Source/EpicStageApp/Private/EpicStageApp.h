// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "StageAppBeaconReceiver.h"
#include "StageAppRouteHandler.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class FEpicStageAppModule : public IModuleInterface
{
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface
	
	/** Handler for WebSocket routes. */
	FStageAppRouteHandler RouteHandler;

private:
	/** Receiver that responds to beacon messages from the stage app. */
	FStageAppBeaconReceiver StageAppBeaconReceiver;

	/** Delegate for when the websocket server starts. */
	FDelegateHandle WebSocketServerStartedDelegate;
};
