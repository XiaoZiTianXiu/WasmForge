// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ViewModels/WorldStreamingSpatialPlotViewExtender.h"
#include "ViewModels/WorldStreamingTimingViewExtender.h"
#include "Modules/ModuleInterface.h"
#include "WorldStreamingInsightsTraceModule.h"

class FWorldStreamingInsightsModule : public IModuleInterface
{
public:
	static FWorldStreamingInsightsModule& Get();

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	FWorldStreamingInsightsTraceModule TraceModule;
	FWorldStreamingSpatialPlotViewExtender SpatialPlotViewExtender;
	FWorldStreamingTimingViewExtender TimingViewExtender;
};