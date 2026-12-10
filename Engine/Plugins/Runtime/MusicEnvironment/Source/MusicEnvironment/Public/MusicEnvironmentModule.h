// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

/**
 * The public interface of the MusicEnvironment module
 */
class FMusicEnvironmentModule
	: public IModuleInterface
{
public:

	static inline FMusicEnvironmentModule& Get()
	{
		return FModuleManager::LoadModuleChecked<FMusicEnvironmentModule>("MusicEnvironment");
	}
};
