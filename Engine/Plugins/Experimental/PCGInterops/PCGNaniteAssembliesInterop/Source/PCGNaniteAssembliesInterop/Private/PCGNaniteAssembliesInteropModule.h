// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Stats/Stats.h"

DECLARE_LOG_CATEGORY_EXTERN(LogPCGNaniteAssembliesInterop, Log, All);

class FPCGNaniteAssembliesInteropModule final : public IModuleInterface
{
public:
	// ~IModuleInterface implementation
	virtual bool SupportsDynamicReloading() override { return true; };
	// ~End IModuleInterface implementation
};
