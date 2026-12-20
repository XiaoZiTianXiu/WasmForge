// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/**
 * Online subsystem module class (Wasm Implementation)
 * Registers WASM_SUBSYSTEM ("WASM") with FOnlineSubsystemModule.
 */
class FOnlineSubsystemWasmModule : public IModuleInterface
{
private:
	class FOnlineFactoryWasm* WasmFactory;

public:
	FOnlineSubsystemWasmModule()
		: WasmFactory(nullptr)
	{
	}

	virtual ~FOnlineSubsystemWasmModule() = default;

	// IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	virtual bool SupportsDynamicReloading() override
	{
		return false;
	}
	virtual bool SupportsAutomaticShutdown() override
	{
		return false;
	}
};
