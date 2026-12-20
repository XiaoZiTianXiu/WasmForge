// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IHeadMountedDisplayModule.h"
#include "Modules/ModuleManager.h"

/**
 * Public module interface for the Wasm WebXR HMD plugin.
 */
class IWebXRHMDModule : public IHeadMountedDisplayModule
{
public:
	static inline IWebXRHMDModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IWebXRHMDModule>("WebXRHMD");
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded("WebXRHMD");
	}
};
