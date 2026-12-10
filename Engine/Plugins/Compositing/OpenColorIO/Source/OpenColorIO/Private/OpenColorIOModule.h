// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IOpenColorIOModule.h"

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"
#include "Templates/UniquePtr.h"


DECLARE_LOG_CATEGORY_EXTERN(LogOpenColorIO, Log, All);


class FOpenColorIODisplayManager;

/**
 * Implements the OpenColorIO module.
 */
class FOpenColorIOModule : public IOpenColorIOModule
{
public:

	FOpenColorIOModule();
	virtual ~FOpenColorIOModule() = default;

	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface

	//~ Begin IOpenColorIOModule
	virtual FOpenColorIODisplayManager& GetDisplayManager() override;
	//~ End IOpenColorIOModule

private:

	TUniquePtr<FOpenColorIODisplayManager> DisplayManager;
};

