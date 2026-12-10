// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleInterface.h"

class FCascadeRuntimeModule : public IModuleInterface
{
public:
	//~ BEGIN IModuleInterface Impl
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ END IModuleInterface Impl

private:
	FDelegateHandle KillParticlesHandle;
	FDelegateHandle UpdateParticleMemoryStatsHandle;
	FDelegateHandle PostEngineInitHandle;
	FDelegateHandle EnginePreExitHandle;
	FDelegateHandle WorldInitializedActorsHandle;
#if WITH_EDITOR
	FDelegateHandle FXSystemRefreshNeededHandle;
	FDelegateHandle DrawFXSystemHelpersHandle;
#endif
	bool bRegisteredDefaultFXSystem = false;
	bool bBoundCacheParticleParametersDelegate = false;
};

