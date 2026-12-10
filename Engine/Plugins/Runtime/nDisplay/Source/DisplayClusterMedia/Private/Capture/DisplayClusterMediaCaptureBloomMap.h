// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Capture/DisplayClusterMediaCaptureBase.h"

#include "Delegates/IDelegateInstance.h"
#include "Render/PostProcess/DisplayClusterBloomMap.h"

struct FDisplayClusterConfiguration_BloomSettings;


/**
 * Bloom map output, on a map node. Every frame it renders a cube capture at the bloom ViewPoint's eye, or at an ICVFX
 * camera's eye for its inner frustum, and sends it through a media output, averaged down to the map size and packed
 * into a 3 x 2 image of faces. A camera's map is sent only while its inner frustum renders and needs a map of its own.
 *
 * A capture larger than the map supersamples it. With temporal anti-aliasing the cube is turned by a different fraction
 * of a texel each frame and the map sent is the average of the last frames, each turned back to world axes.
 *
 * Enable Seamless Bloom, Inner Frustum and the ViewPoint are read every frame; the map's sizes, encoding and transport
 * are fixed when the capture is created.
 */
class FDisplayClusterMediaCaptureBloomMap
	: public FDisplayClusterMediaCaptureBase
{
public:

	/**
	 * The map renderer is shared by the node's outputs of the same map, which then send the same capture.
	 *
	 * @param CameraId - Name of the ICVFX camera whose map is sent; empty for the ViewPoint's map
	 */
	FDisplayClusterMediaCaptureBloomMap(
		const FString& MediaId,
		const FString& ClusterNodeId,
		const FDisplayClusterConfiguration_BloomSettings& BloomSettings,
		const FString& CameraId,
		const TSharedRef<UE::DisplayCluster::Bloom::FMapRenderer, ESPMode::ThreadSafe>& SharedMapRenderer,
		UMediaOutput* MediaOutput,
		UDisplayClusterMediaOutputSynchronizationPolicy* SyncPolicy
	);

	virtual ~FDisplayClusterMediaCaptureBloomMap() override;

public:

	//~ Begin FDisplayClusterMediaCaptureBase
	virtual bool StartCapture() override;
	virtual void StopCapture() override;
	//~ End FDisplayClusterMediaCaptureBase

protected:

	//~ Begin FDisplayClusterMediaCaptureBase
	virtual FIntPoint GetCaptureSize() const override;
	virtual bool ShouldEncodePQ_RenderThread() const override;
	//~ End FDisplayClusterMediaCaptureBase

private:

	/** Renders this frame's capture and queues its export. Runs once per frame after the world has ticked. */
	void RenderMap();

	/** Adds the capture to the history, packs the history's average into the image and passes it to the media capture */
	void ExportMap_RenderThread(FRHICommandListImmediate& RHICmdList, const UE::DisplayCluster::Bloom::FMapCaptureFrame& Frame);

private:

	/** RenderMap's binding to the cluster post-tick */
	FDelegateHandle PostTickHandle;

	/** Name of the ICVFX camera whose map is sent; empty for the ViewPoint's map */
	const FString CameraId;

	/** Face size of the map sent */
	const int32 MapSize;

	/** Face size of the cube capture */
	const int32 CaptureSize;

	/** Frames averaged, each with its own jitter; 1 without temporal anti-aliasing */
	const int32 TemporalFrames;

	/** Whether the image is PQ-encoded (10-bit) rather than sent as 16-bit float */
	const bool bEncodePQ;

	/** Scale applied to scene values before encoding */
	const float TransportScale;

	/** Size of the image sent: the media output's requested size, or exactly 3 x 2 faces */
	FIntPoint ImageSize = FIntPoint::ZeroValue;

	/** Whether the six faces fit in the image; the map is not sent otherwise */
	bool bFacesFit = true;

	/** Renders the capture and keeps the history the map is averaged from, shared by the node's outputs of the same map */
	const TSharedRef<UE::DisplayCluster::Bloom::FMapRenderer, ESPMode::ThreadSafe> MapRenderer;
};
