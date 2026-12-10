// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "Modules/ModuleInterface.h"
#include "NetworkPredictionTraceModule.h"
#include "Trace/StoreService.h"

struct FInsightsMajorTabExtender;

namespace UE
{
namespace Trace 
{
	class FStoreClient;
}
}

class FNetworkPredictionInsightsModule : public IModuleInterface
{
public:
	// IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	static void StartNetworkTrace();

	FNetworkPredictionTraceModule NetworkPredictionTraceModule;

	FTSTicker::FDelegateHandle TickerHandle;
	FDelegateHandle StoreServiceHandle;

	//TWeakPtr<FTabManager> WeakTimingProfilerTabManager;

	static const FName InsightsTabName;	
};
