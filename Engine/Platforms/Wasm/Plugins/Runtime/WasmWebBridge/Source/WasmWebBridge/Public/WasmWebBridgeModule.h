// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge Web Bridge module interface.

#pragma once

#include "Modules/ModuleInterface.h"

class FWasmWebBridgeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
