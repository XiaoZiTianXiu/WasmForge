// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Stats/Stats.h"

/** Module for experimental plugin that provides access to FastGeo components. To be removed when FastGeo exits experimental. */
class FPCGFastGeoInteropModule final : public IModuleInterface
{
public:
	//~ IModuleInterface implementation
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	virtual bool SupportsDynamicReloading() override { return true; }
	//~ End IModuleInterface implementation

#if WITH_EDITOR
	void OnFastGeoComponentsPreRecreate(const TArray<struct FFastGeoRegisteredComponent>& InComponents) const;
#endif
};
