// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/DisplayClusterMediaInputBase.h"

#include "Templates/RefCounting.h"
#include "Templates/SharedPointer.h"

class FSceneViewFamilyContext;
class IDisplayClusterViewportManagerProxy;
struct FDisplayClusterConfiguration_BloomSettings;
struct IPooledRenderTarget;


/**
 * Bloom map input, on a render node. Before the node's views render, it reads the map image a map node sent, decodes it
 * and hands the map cube to nDisplay's bloom, which reads its wide stages from it: the ViewPoint's map for the outer
 * viewports, or an ICVFX camera's for its inner frustum.
 */
class FDisplayClusterMediaInputBloomMap
	: public FDisplayClusterMediaInputBase
{
public:

	/** @param CameraId - Name of the ICVFX camera whose map is received; empty for the ViewPoint's map */
	FDisplayClusterMediaInputBloomMap(
		const FString& MediaId,
		const FString& ClusterNodeId,
		const FDisplayClusterConfiguration_BloomSettings& BloomSettings,
		const FString& CameraId,
		UMediaSource* MediaSource
	);

	virtual ~FDisplayClusterMediaInputBloomMap() override;

public:

	//~ Begin FDisplayClusterMediaInputBase
	virtual bool Play() override;
	virtual void Stop() override;
	//~ End FDisplayClusterMediaInputBase

private:

	/** Queues this frame's import ahead of the views' rendering */
	void OnPreSubmitViewFamilies(TArray<FSceneViewFamilyContext*>&);

	/** Reads the media texture into a map cube and hands it to the viewport manager's bloom */
	void ImportMap_RenderThread(FRHICommandListImmediate& RHICmdList, IDisplayClusterViewportManagerProxy& ViewportManagerProxy);

	/** Hands the viewport manager's bloom the map of the camera, or the ViewPoint's map for an empty camera; nullptr to stop using it */
	static void SetMap_RenderThread(IDisplayClusterViewportManagerProxy& ViewportManagerProxy, const FString& InCameraId, const TRefCountPtr<IPooledRenderTarget>& Map);

private:

	/** Name of the ICVFX camera whose map is received; empty for the ViewPoint's map */
	const FString CameraId;

	/** Face size of the map received */
	const int32 MapSize;

	/** Whether the image is PQ-encoded (10-bit) rather than 16-bit float */
	const bool bDecodePQ;

	/** Scale the values were sent with */
	const float TransportScale;

	/** Whether the map node sent the map last frame (game thread) */
	bool bMapSentLastFrame = false;

	/** Proxy of the viewport manager the map was last handed to (game thread), so it can be taken back when reading stops */
	TWeakPtr<IDisplayClusterViewportManagerProxy, ESPMode::ThreadSafe> ViewportManagerProxyWeakPtr;
};
