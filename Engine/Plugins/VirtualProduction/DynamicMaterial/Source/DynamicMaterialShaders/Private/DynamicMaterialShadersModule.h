// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

namespace UE::DynamicMaterialShaders::Internal
{
	static inline const TCHAR* VirtualShaderMountPoint = TEXT("/Plugin/MaterialDesigner");
}

class FDynamicMaterialShadersModule : public IModuleInterface
{
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	//~ End IModuleInterface interface
};
