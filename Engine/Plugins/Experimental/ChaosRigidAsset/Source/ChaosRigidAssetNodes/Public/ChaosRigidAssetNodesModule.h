// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

class FChaosRigidAssetNodesModule : public IModuleInterface
{
public:

	CHAOSRIGIDASSETNODES_API virtual void StartupModule() override;
	CHAOSRIGIDASSETNODES_API virtual void ShutdownModule() override;

private:
};