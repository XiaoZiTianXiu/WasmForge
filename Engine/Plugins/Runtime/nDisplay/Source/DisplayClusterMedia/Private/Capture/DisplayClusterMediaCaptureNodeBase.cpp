// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Capture/DisplayClusterMediaCaptureNodeBase.h"

#include "Config/IDisplayClusterConfigManager.h"
#include "Engine/Engine.h"

#include "DisplayClusterConfigurationTypes.h"

#include "IDisplayCluster.h"
#include "IDisplayClusterCallbacks.h"

#include "RHICommandList.h"
#include "RHIResources.h"


FDisplayClusterMediaCaptureNodeBase::FDisplayClusterMediaCaptureNodeBase(
	const FString& InMediaId,
	const FString& InClusterNodeId,
	UMediaOutput* InMediaOutput,
	UDisplayClusterMediaOutputSynchronizationPolicy* SyncPolicy
)
	: FDisplayClusterMediaCaptureBase(InMediaId, InClusterNodeId, InMediaOutput, SyncPolicy)
{
}


bool FDisplayClusterMediaCaptureNodeBase::StartCapture()
{
	const bool bStarted = FDisplayClusterMediaCaptureBase::StartCapture();

	// The media capture restarts itself after a failed start, so subscribe either way (export skips a missing capture).
	// RemoveAll keeps a repeated start to one binding.
	IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPostBackbufferUpdated_RenderThread().RemoveAll(this);
	IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPostBackbufferUpdated_RenderThread().AddRaw(this, &FDisplayClusterMediaCaptureNodeBase::OnPostBackbufferUpdated_RenderThread);

	return bStarted;
}

void FDisplayClusterMediaCaptureNodeBase::StopCapture()
{
	// Stop rendering notifications
	IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPostBackbufferUpdated_RenderThread().RemoveAll(this);

	// Stop capturing
	FDisplayClusterMediaCaptureBase::StopCapture();
}

void FDisplayClusterMediaCaptureNodeBase::OnPostBackbufferUpdated_RenderThread(FRHICommandListImmediate& RHICmdList, FViewport* Viewport)
{
	// Pass to the children
	ProcessPostBackbufferUpdated_RenderThread(RHICmdList, Viewport);
}
