// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

// BandwidthDebugDelegates module
// Debug Visualizer for client side bandwidth data

class FBandwidthDebugDelegatesModule : public IModuleInterface
{
	void StartupModule()
	{
		ClientBandwidthDebugger = FModuleManager::Get().LoadModule("ClientBandwidthDebugVisualizer");
	}

	void ShutdownModule()
	{
		FModuleManager::Get().UnloadModule("ClientBandwidthDebugVisualizer", true);
		ClientBandwidthDebugger = nullptr;
	}

	IModuleInterface* ClientBandwidthDebugger = nullptr;
};

IMPLEMENT_MODULE(FBandwidthDebugDelegatesModule, BandwidthDebugDelegates)