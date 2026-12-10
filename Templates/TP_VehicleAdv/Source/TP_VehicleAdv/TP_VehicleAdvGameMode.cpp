// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TP_VehicleAdvGameMode.h"
#include "TP_VehicleAdvPlayerController.h"

ATP_VehicleAdvGameMode::ATP_VehicleAdvGameMode()
{
	PlayerControllerClass = ATP_VehicleAdvPlayerController::StaticClass();
}
