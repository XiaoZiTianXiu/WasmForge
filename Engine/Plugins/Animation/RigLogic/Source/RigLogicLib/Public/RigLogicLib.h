// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifndef RIGLOGIC_MODULE_DISCARD

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

DECLARE_LOG_CATEGORY_EXTERN(LogRigLogicLib, Log, All);

class FRigLogicLib : public IModuleInterface
{
public:
	void StartupModule() override;
	void ShutdownModule() override;
};

#endif  // RIGLOGIC_MODULE_DISCARD
