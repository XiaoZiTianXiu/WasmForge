// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "ClientBandwidthDebugVisualizer.h"

// ClientBandwidthDebugVisualizer module
// Debug Visualizer for client side bandwidth data

class FClientBandwidthDebugVisualizerModule : public IModuleInterface
{
	void StartupModule()
	{
		UClientBandwidthDebugVisualizer::Get().Initialize();
	}

	void ShutdownModule()
	{
		// At engine exit the object system is torn down (StaticExit) before modules are unloaded, which destroys the
		// visualizer and leaves the static instance dangling. Only tear down on a runtime unload while UObjects are still alive.
		if (UObjectInitialized() && !IsEngineExitRequested())
		{
			UClientBandwidthDebugVisualizer::Get().Shutdown();
		}
	}
};

IMPLEMENT_MODULE(FClientBandwidthDebugVisualizerModule, ClientBandwidthDebugVisualizer)