// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "Math/MathFwd.h"
#include "Math/NumericLimits.h"
#include "Math/Vector.h"
#include "RendererInterface.h"
#include "Templates/RefCounting.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

#include "Render/PostProcess/IDisplayClusterBloom.h"
#include "ShaderParameters/DisplayClusterShaderParameters_Bloom.h"

#include <atomic>

class ADisplayClusterRootActor;
class FDisplayClusterViewport;
class FDisplayClusterViewport_Context;
class FDisplayClusterViewportConfiguration;
class FRDGBuilder;
class FSceneView;
class UDisplayClusterCameraComponent;
class UDisplayClusterICVFXCameraComponent;
struct FMinimalViewInfo;
struct FPostProcessMaterialInputs;
struct FScreenPassTexture;

namespace UE::DisplayCluster::Bloom
{
	class FMapRenderer;

	/**
	 * Returns the ViewPoint the bloom map is rendered at: the named ViewPoint component of the root actor, or its default
	 * ViewPoint when the name is empty. nullptr if there is no such component.
	 */
	UDisplayClusterCameraComponent* FindMapViewPoint(const ADisplayClusterRootActor& InRootActor, const FString& InViewPointId);

	/**
	 * The ViewPoint's own view, before any projection policy or viewport frustum changes it, and without overscan: the
	 * map is rendered at its location and the bloom is sized against its frame. With a Source Camera, it is the camera's.
	 */
	void GetMapView(const ADisplayClusterRootActor& InRootActor, const UDisplayClusterCameraComponent& InViewPoint, FMinimalViewInfo& OutViewInfo);

	/**
	 * An ICVFX camera's own view, moved by its Frustum Offset and without the inner frustum's field of view multiplier and
	 * overscan: its map is rendered at its location, and its inner frustum and every tile of it are sized against its lens.
	 * false without a cine camera.
	 */
	bool GetCameraMapView(UDisplayClusterICVFXCameraComponent& InCamera, FMinimalViewInfo& OutViewInfo);
}

/**
 * nDisplay's bloom (Stage Settings > Bloom Settings), in place of the engine's.
 *
 * Outer viewports of the bloom's ViewPoint blur their own image for the narrow stages and read the wide stages from a
 * map of the light around the ViewPoint, which they all share. With Inner Frustum, an ICVFX camera's inner frustum and
 * its tiles do the same with a map at the camera's eye, or with the ViewPoint's map when it would be the same. A map
 * comes from a map node over media, or this node renders it when it receives none. Each viewport manager makes one and
 * shares it with its proxy; viewport managers that render together, such as a movie render's one per cluster node, can
 * share one instead (IDisplayClusterViewportManager::SetBloom). It reads the cluster node, the root actor and the settings
 * from the configuration of the viewport or viewport manager that calls it.
 *
 * Until its first map arrives, a view keeps the engine's bloom. A view that gets this bloom loses the engine's lens
 * flares and bloom dirt mask, which the engine draws only with its own Gaussian bloom.
 */
class FDisplayClusterBloom
	: public IDisplayClusterBloom
	, public TSharedFromThis<FDisplayClusterBloom, ESPMode::ThreadSafe>
{
public:
	FDisplayClusterBloom();
	virtual ~FDisplayClusterBloom() override;

public:
	/**
	 * Game thread, after the context's view is calculated. Decides whether a viewport context gets this bloom this frame,
	 * which map it reads, and the frame its sizes are measured against: the ViewPoint's for its outer viewports, the
	 * camera's lens for an inner frustum and its tiles, so the viewports reading one map all get the same glow. A
	 * viewport on a GPU other than the first, or one that renders from away from its map's eye, keeps the engine's
	 * bloom, logged once. A context that doesn't render this frame (fed by media, overridden by another viewport,
	 * skipped or frozen) gets nothing, so no map is rendered for it.
	 *
	 * @param InViewport   - Viewport the context belongs to
	 * @param InOutContext - Context to update
	 */
	void UpdateContext(const FDisplayClusterViewport& InViewport, FDisplayClusterViewport_Context& InOutContext);

	/**
	 * Game thread. Hands a view's bloom over from the engine once its map is there, and renders this node's own map once a
	 * frame when a view that renders needs one. Logs once when a view keeps the engine's bloom because it uses convolution bloom, or
	 * because a node set to receive a map has received none for a while. A path-traced view that leaves out a lighting
	 * component keeps the engine's bloom, as the maps have every component.
	 */
	void SetupSceneView(const FDisplayClusterViewport& InViewport, const FDisplayClusterViewport_Context& InContext, FSceneView& InOutView);

	/** Render thread. Whether SetupSceneView handed the view's bloom over to this one. */
	static bool ShouldAddPass(const FDisplayClusterViewport_Context& InContext, const FSceneView& InView);

	/** Render thread. Adds this bloom to a view of the context. */
	FScreenPassTexture AddPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FDisplayClusterViewport_Context& InContext);

	/**
	 * Render thread. Sets a map the views read, received from a map node or rendered here; nullptr to stop using it.
	 *
	 * @param InMapName - NAME_None for the ViewPoint's map, or the name of the ICVFX camera the map is for
	 */
	void SetMap_RenderThread(const FName InMapName, const TRefCountPtr<IPooledRenderTarget>& InMap);

	/**
	 * Game thread. Once a frame for each viewport manager rendering with this bloom, after its views are set up: releases
	 * this node's own maps when no view has read them for a while.
	 */
	void FinalizeNewFrame(const FDisplayClusterViewportConfiguration& InConfiguration);

	//~ Begin IDisplayClusterBloom
	virtual void Release() override;
	//~ End IDisplayClusterBloom

private:
	/** A map the views read: the ViewPoint's, or an ICVFX camera's (game thread) */
	struct FMap
	{
		/** The ICVFX camera the map is for; unset for the ViewPoint's map */
		TWeakObjectPtr<UDisplayClusterICVFXCameraComponent> Camera;

		/** The map's eye this frame */
		FVector EyeLocation = FVector::ZeroVector;

		/** Horizontal scale (projection M00) of the frame the bloom of its views is sized against this frame */
		float LensProjectionM00 = 0.f;

		/** For a camera: whether its inner frustum reads the ViewPoint's map this frame rather than this one */
		bool bReadsViewPointMap = false;

		/** GFrameCounter of the frame the eye and frame were found on */
		uint64 ViewFrame = TNumericLimits<uint64>::Max();

		/** This node's own capture of the map, when it renders one */
		TSharedPtr<UE::DisplayCluster::Bloom::FMapRenderer, ESPMode::ThreadSafe> LocalRenderer;

		/** Root actor LocalRenderer captures for */
		TObjectKey<ADisplayClusterRootActor> LocalRootActor;

		/** GFrameCounter of the frame the local map was last rendered on */
		uint64 LastLocalFrame = TNumericLimits<uint64>::Max();

		/** Whether the local map of frame LastLocalFrame was queued ahead of its views */
		bool bLocalQueued = false;

		/** Whether a cluster node rendering a camera's map itself has been logged */
		bool bLocalMapLogged = false;

		/** FPlatformTime::Seconds when a view first waited for the received map; negative before */
		double MissingMapSinceSeconds = -1.0;

		/** Whether the missing map has been logged */
		bool bMissingMapLogged = false;
	};

	/** A map and its blurs, shared by every view that reads it (render thread) */
	struct FMapRenderThread
	{
		TRefCountPtr<IPooledRenderTarget> Map;
		FDisplayClusterShadersBloomState State;
	};

	/** Whether a viewport context gets this bloom this frame. */
	static bool IsEnabled(const FDisplayClusterViewport_Context& InContext);

	/** Game thread. The ICVFX camera whose inner frustum the viewport is, or is a tile of; nullptr for other viewports. */
	UDisplayClusterICVFXCameraComponent* FindInnerFrustumCamera(const ADisplayClusterRootActor& InRootActor, const FDisplayClusterViewport& InViewport) const;

	/** Game thread. Finds the ViewPoint's map's eye and frame once a frame. Returns false without the ViewPoint. */
	bool UpdateViewPointMapView(const ADisplayClusterRootActor& InRootActor, const FString& InViewPointId);

	/** Game thread. Finds a camera's map's eye and frame, and whether its inner frustum reads the ViewPoint's map, once a frame. */
	FMap* UpdateCameraMapView(const ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera);

	/** Game thread. Returns the map named, nullptr if there is none. */
	FMap* FindMap(const FName InMapName);

	/** Game thread. Whether the configuration's node renders the map itself rather than receiving it over media. */
	bool ShouldRenderLocalMap(const FDisplayClusterViewportConfiguration& InConfiguration, const FName InMapName, const FMap& InMap) const;

	/** Game thread. Whether the views have the map, received or rendered here. */
	bool HasMap(const FName InMapName) const;

	/** Game thread. Logs once when the configuration's node, set to receive the map, has received none for a while. */
	void LogMissingMap(const FDisplayClusterViewportConfiguration& InConfiguration, const FName InMapName, FMap& InOutMap);

	/** Game thread. Renders this node's own map, once a frame. Returns whether this frame's map is queued ahead of the views. */
	bool UpdateLocalMap(const FDisplayClusterViewportConfiguration& InConfiguration, const FName InMapName, FMap& InOutMap);

	/** Game thread. Destroys this node's capture of the map and stops reading it. */
	void ReleaseLocalMap(const FName InMapName, FMap& InOutMap);

private:
	/** The ViewPoint's map (game thread) */
	FMap ViewPointMap;

	/** The ICVFX cameras' maps, by camera name (game thread) */
	TMap<FName, FMap> CameraMaps;

	/** Whether a viewport on another GPU has been logged (game thread) */
	bool bOtherGPULogged = false;

	/** Whether a viewport that renders from away from its map's eye has been logged (game thread) */
	bool bOtherEyeLogged = false;

	/** Whether the views have the ViewPoint's map: written by the render thread, read by the game thread */
	std::atomic<bool> bHasMap{ false };

	/** Names of the cameras whose map the views have: written by the render thread, read by the game thread */
	TSet<FName> CamerasWithMap;

	/** Guards CamerasWithMap */
	mutable FCriticalSection CamerasWithMapLock;

	/** The ViewPoint's map and its blurs (render thread) */
	FMapRenderThread ViewPointMap_RenderThread;

	/** The cameras' maps and their blurs, by camera name, each at a fixed address for the blurs a graph extracts into (render thread) */
	TMap<FName, TUniquePtr<FMapRenderThread>> CameraMaps_RenderThread;
};
