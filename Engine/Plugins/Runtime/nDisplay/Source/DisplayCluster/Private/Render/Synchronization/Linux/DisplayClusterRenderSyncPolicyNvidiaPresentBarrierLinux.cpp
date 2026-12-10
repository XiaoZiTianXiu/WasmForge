// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Synchronization/DisplayClusterRenderSyncPolicyNvidiaPresentBarrier.h"
#include "Misc/ScopeLock.h"


FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier(const TMap<FString, FString>& Parameters)
	: Super(Parameters)
{
}

FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::~FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier()
{
}

bool FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::InitializePresentBarrier(FRHIViewport* ViewportRHI)
{
	return true;
}

bool FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::SynchronizeClusterRendering(FRHIViewport* ViewportRHI, int32& InOutSyncInterval)
{
	// Wait unless the frame is rendered
	WaitForFrameCompletion(ViewportRHI);
	// Sync on the network barrier
	SyncOnBarrier();
	// Ask engine to present the frame
	return true;
}

void FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::OnFramePresented(bool bNativePresent)
{
}

void FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::LogPresentBarrierStats()
{
}

bool FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::GetPresentBarrierStats(int64& OutPresentCount, int64& OutPresentInSyncCount, int64& OutFlipInSyncCount, int64& OutRefreshCount) const
{
	// No present barrier on Linux: the statistics are never read (UpdatePresentBarrierStats does nothing)
	bPresentBarrierStatsRequested = true;

	FScopeLock Lock(&PresentBarrierStatsCS);
	return PresentBarrierStats.bValid;
}

void FDisplayClusterRenderSyncPolicyNvidiaPresentBarrier::UpdatePresentBarrierStats()
{
}
