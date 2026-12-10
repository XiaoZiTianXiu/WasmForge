// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDisplayClusterLightCardEditorShaders.h"
#include "UObject/WeakObjectPtr.h"

/**
 * Display Cluster editor module
 */
class FDisplayClusterLightCardEditorShadersModule :
	public IDisplayClusterLightCardEditorShaders
{
public:
	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
