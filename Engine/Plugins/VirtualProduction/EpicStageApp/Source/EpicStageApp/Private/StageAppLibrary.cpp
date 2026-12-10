// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StageAppLibrary.h"
#include "StageAppVersion.h"
#include "RemoteControlSettings.h"

FString UStageAppFunctionLibrary::GetAPIVersion()
{
	return FString::Printf(TEXT("%u.%u.%u"),
		FEpicStageAppAPIVersion::Major,
		FEpicStageAppAPIVersion::Minor,
		FEpicStageAppAPIVersion::Patch);
}

int32 UStageAppFunctionLibrary::GetRemoteControlWebInterfacePort()
{
	return static_cast<int32>(GetDefault<URemoteControlSettings>()->RemoteControlWebInterfacePort);
}