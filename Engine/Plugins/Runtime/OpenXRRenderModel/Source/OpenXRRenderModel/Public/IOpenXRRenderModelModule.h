// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class IOpenXRRenderModelModule : public IModuleInterface
{
public:
	static FORCEINLINE IOpenXRRenderModelModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IOpenXRRenderModelModule>("OpenXRRenderModel");
	}

	static FORCEINLINE bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded("OpenXRRenderModel");
	}

	// True iff the active OpenXR runtime advertised both render-model extensions and all PFNs resolved.
	virtual bool IsExtensionEnabled() const = 0;
};
