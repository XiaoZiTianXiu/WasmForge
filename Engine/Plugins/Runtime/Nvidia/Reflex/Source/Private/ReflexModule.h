// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#include "ReflexLatencyMarkers.h"
#include "ReflexMaxTickRateHandler.h"
#include "ReflexStatsLatencyMarkers.h"

class FReflexModule : public IModuleInterface
{
public:
	FReflexModule() = default;
	~FReflexModule() = default;

	// ~Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	// ~End IModuleInterface
	
	static struct IUnknown* GetD3DDevice();

private:

	TUniquePtr<FReflexMaxTickRateHandler> ReflexMaxTickRateHandler;
	TUniquePtr<FReflexLatencyMarkers> ReflexLatencyMarker;
	TUniquePtr<FReflexStatsLatencyMarkers> ReflexStatsLatencyMarker;
};