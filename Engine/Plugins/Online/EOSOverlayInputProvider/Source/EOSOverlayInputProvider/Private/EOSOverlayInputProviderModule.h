// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "EOSOverlayInputProviderPreProcessor.h"

class FEOSOverlayInputProviderModule : public IModuleInterface
{
public:
	FEOSOverlayInputProviderModule() = default;
	~FEOSOverlayInputProviderModule() = default;

private:
	void StartupTicker();
	void ShutdownTicker();
	bool Tick(float);

	// ~Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	// ~End IModuleInterface

	bool IsRenderReady();

private:
	FTSTicker::FDelegateHandle TickerHandle;

	bool bRenderReady = false;

	TSharedPtr<FEOSOverlayInputProviderPreProcessor> InputPreprocessor;
};