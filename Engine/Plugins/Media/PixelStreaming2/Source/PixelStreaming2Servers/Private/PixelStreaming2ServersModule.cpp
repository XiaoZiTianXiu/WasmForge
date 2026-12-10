// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreaming2ServersModule.h"

FPixelStreaming2ServersModule& FPixelStreaming2ServersModule::Get()
{
	return FModuleManager::LoadModuleChecked<FPixelStreaming2ServersModule>("PixelStreaming2Servers");
}

void FPixelStreaming2ServersModule::StartupModule()
{
	// Any startup logic require goes here.
}

IMPLEMENT_MODULE(FPixelStreaming2ServersModule, PixelStreaming2Servers)
