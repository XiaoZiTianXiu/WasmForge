// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#define PARAMETRICSURFACEEXTENSION_MODULE_NAME TEXT("ParametricSurfaceExtension")

/**
 * This module exposes additional features for assets containing CoreTech data.
 */
class FParametricSurfaceExtensionModule : public IModuleInterface
{
public:
    static FParametricSurfaceExtensionModule& Get();
    static bool IsAvailable();

private:
	virtual void StartupModule() override;
};
