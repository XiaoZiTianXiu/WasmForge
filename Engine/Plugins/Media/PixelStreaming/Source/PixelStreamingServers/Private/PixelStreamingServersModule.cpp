// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreamingServersModule.h"

FPixelStreamingServersModule& FPixelStreamingServersModule::Get()
{
	return FModuleManager::LoadModuleChecked<FPixelStreamingServersModule>("PixelStreamingServers");
}

void FPixelStreamingServersModule::StartupModule()
{
	// Any startup logic require goes here.
}

IMPLEMENT_MODULE(FPixelStreamingServersModule, PixelStreamingServers)
