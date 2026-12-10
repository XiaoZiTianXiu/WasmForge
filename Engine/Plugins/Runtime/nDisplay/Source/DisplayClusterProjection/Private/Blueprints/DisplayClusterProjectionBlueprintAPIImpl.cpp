// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterProjectionBlueprintAPIImpl.h"
#include "Blueprints/DisplayClusterProjectionBlueprintLib.h"

//////////////////////////////////////////////////////////////////////////////////////////////
// Policy: CAMERA
//////////////////////////////////////////////////////////////////////////////////////////////
void UDisplayClusterProjectionBlueprintAPIImpl::CameraPolicySetCamera(const FString& ViewportId, UCameraComponent* NewCamera, float FOVMultiplier)
{
	UDisplayClusterProjectionBlueprintLib::CameraPolicySetCamera(ViewportId, NewCamera, FOVMultiplier);
}
