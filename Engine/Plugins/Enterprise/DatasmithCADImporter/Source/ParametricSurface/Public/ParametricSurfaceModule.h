// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#define PARAMETRICSURFACE_MODULE_NAME TEXT("ParametricSurface")

/**
 * This module exposes additional features for assets containing Parametric data.
 */
class FParametricSurfaceModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;

	static FParametricSurfaceModule& Get();
	static bool IsAvailable();

	static PARAMETRICSURFACE_API class UDatasmithParametricSurfaceData* CreateParametricSurface();
};
