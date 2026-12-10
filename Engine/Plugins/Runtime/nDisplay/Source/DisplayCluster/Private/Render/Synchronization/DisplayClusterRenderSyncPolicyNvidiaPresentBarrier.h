// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Synchronization/DisplayClusterRenderSyncPolicyNvidiaBase.h"
#include "DisplayClusterConfigurationStrings.h"
#include "HAL/CriticalSection.h"
#include "Templates/PimplPtr.h"

#include <atomic>

/**
 * NVIDIA Present Barrier synchronization policy (new NVDIA sync approach)
 */
class FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier
	: public FDisplayClusterRenderSyncPolicyNvidiaBase
{
private:
	using Super = FDisplayClusterRenderSyncPolicyNvidiaBase;

public:
	FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier(const TMap<FString, FString>& Parameters);
	virtual ~FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier();

	//~ Begin IDisplayClusterRenderSyncPolicy interface
public:

	/** Returns name of this policy implementation */
	virtual FName GetName() const override
	{
		return FName(DisplayClusterConfigurationStrings::config::cluster::render_sync::NvidiaPresentBarrier);
	}

	/** Performs rendering and frame output synchronization */
	virtual bool SynchronizeClusterRendering(FRHIViewport* ViewportRHI, int32& InOutSyncInterval) override;

	/** The present barrier frame statistics the RHI thread read at the last present since they were first requested */
	virtual bool GetPresentBarrierStats(int64& OutPresentCount, int64& OutPresentInSyncCount, int64& OutFlipInSyncCount, int64& OutRefreshCount) const override;

	//~ End IDisplayClusterRenderSyncPolicy interface

private:
	/** Handles frame presentation events */
	void OnFramePresented(bool bNativePresent);

	/** Prints present barrier stats to the log */
	void LogPresentBarrierStats();

	/** RHI thread: reads the present barrier statistics into PresentBarrierStats */
	void UpdatePresentBarrierStats();

	/** Present barrier statistics, read on the RHI thread, which owns the barrier client */
	struct FPresentBarrierStats
	{
		int64 PresentCount = 0;
		int64 PresentInSyncCount = 0;
		int64 FlipInSyncCount = 0;
		int64 RefreshCount = 0;
		bool bValid = false;
	};

	mutable FCriticalSection PresentBarrierStatsCS;
	FPresentBarrierStats PresentBarrierStats;

	/** Set by the first GetPresentBarrierStats call: from then on the RHI thread reads the statistics at each present */
	mutable std::atomic<bool> bPresentBarrierStatsRequested = false;

private:
	/** Initializes NVIDIA present barrier */
	bool InitializePresentBarrier(FRHIViewport* ViewportRHI);

	struct FData;
	TPimplPtr<FData> Data;
};
