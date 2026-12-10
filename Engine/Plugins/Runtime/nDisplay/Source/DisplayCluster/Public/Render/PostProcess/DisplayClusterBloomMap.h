// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "Math/NumericLimits.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "RenderGraphFwd.h"
#include "RendererInterface.h"
#include "Templates/RefCounting.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class ADisplayClusterRootActor;
class ASceneCaptureCube;
class FTextureRenderTargetResource;
class IDisplayClusterViewportManagerProxy;
class UDisplayClusterICVFXCameraComponent;

/**
 * The maps of light that nDisplay's bloom reads its wide stages from (FDisplayClusterConfiguration_BloomSettings): one
 * around the bloom's ViewPoint for the outer viewports, and with Inner Frustum one around each ICVFX camera that needs
 * its own for its inner frustum. A map node renders them and sends them to the render nodes over media; a node that
 * receives none renders its own.
 */
namespace UE::DisplayCluster::Bloom
{
	/** One frame's capture for a bloom map, passed from the game thread to the render thread. */
	struct FMapCaptureFrame
	{
		/** Cube capture: scene color without pre-exposure */
		FTextureRenderTargetResource* CaptureResource = nullptr;

		/** Orientation the cube was captured at */
		FQuat Rotation = FQuat::Identity;

		/** Frames the history averages */
		int32 NumFrames = 1;

		/** GFrameCounter of the frame the capture was rendered in */
		uint64 FrameNumber = 0;

		/** Whether the history starts over with this capture: a new capture actor, another eye, or a pause longer than the history */
		bool bResetHistory = false;
	};

	/**
	 * Renders a map the same way wherever it is made. Each frame a cube capture at the map's eye is averaged down to the
	 * map size into a history of the last frames. A capture larger than the map supersamples it; with temporal
	 * anti-aliasing every frame turns the cube by its own fraction of a capture texel, so the average of the history
	 * catches lights smaller than a texel. Several users in one frame, such as a map node's media outputs, share that
	 * frame's capture and history.
	 */
	class DISPLAYCLUSTER_API FMapRenderer
		: public TSharedFromThis<FMapRenderer, ESPMode::ThreadSafe>
	{
	public:
		/**
		 * Game thread. Renders this frame's capture at the bloom ViewPoint's eye, now and without a view, so a map node
		 * needs no viewports. The capture hides what no outer viewport renders: every nDisplay root actor, the Stage
		 * Settings hide lists, light cards and chromakey cards. A viewport's own hidden content still reaches the map.
		 *
		 * @param InRootActor      - Root actor that owns the ViewPoint
		 * @param InViewPointId    - ViewPoint component the map is rendered at; empty for the root actor's default ViewPoint
		 * @param InCaptureSize    - Face size of the capture, a power of two
		 * @param InTemporalFrames - Frames averaged, each with its own jitter; 1 turns temporal anti-aliasing off
		 * @param OutFrame         - The capture, for AddToHistory_RenderThread
		 *
		 * @return false if no capture was made
		 */
		bool RenderCapture_GameThread(ADisplayClusterRootActor& InRootActor, const FString& InViewPointId, int32 InCaptureSize, int32 InTemporalFrames, FMapCaptureFrame& OutFrame);

		/**
		 * Game thread. As RenderCapture_GameThread(), at an ICVFX camera's eye, for its inner frustum and tiles. The capture
		 * hides what the inner frustum does not render: the camera's hide list takes the Outer Viewport Hide List's place.
		 *
		 * @param InCamera - ICVFX camera of the root actor
		 */
		bool RenderCameraCapture_GameThread(ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera, int32 InCaptureSize, int32 InTemporalFrames, FMapCaptureFrame& OutFrame);

		/**
		 * Render thread. Adds the frame's capture, turned back to world axes and averaged down to the map size, to the
		 * history. A new frame count or map size starts the history over.
		 *
		 * @param OutNumFrames - Frames the history now holds, from its first slot
		 *
		 * @return the history: a 2D array of six slices per frame, the map size per face; nullptr without a capture
		 */
		FRDGTexture* AddToHistory_RenderThread(FRDGBuilder& GraphBuilder, const FMapCaptureFrame& InFrame, int32 InMapSize, int32& OutNumFrames);

		/** Game thread. Destroys the capture actor. */
		void Release_GameThread();

	private:
		/**
		 * Game thread. Renders the capture at an eye.
		 *
		 * @param InEyeId  - Names the eye: another one starts the history over
		 * @param InCamera - ICVFX camera the map is for, whose hide list the capture uses; nullptr for the ViewPoint's map
		 */
		bool RenderCaptureAt_GameThread(ADisplayClusterRootActor& InRootActor, const FString& InEyeId, const FVector& InEyeLocation, const UDisplayClusterICVFXCameraComponent* InCamera, int32 InCaptureSize, int32 InTemporalFrames, FMapCaptureFrame& OutFrame);

	private:
		/** The capture actor, spawned in the root actor's level so the two unload together (game thread) */
		TWeakObjectPtr<ASceneCaptureCube> Capture;

		/** Frames rendered, which picks each frame's jitter outside a cluster (game thread) */
		uint32 RenderedFrames = 0;

		/** The last capture, returned again to later users in the same frame (game thread) */
		FMapCaptureFrame LastFrame;

		/** Eye of the last capture: its ViewPoint's or camera's name (game thread) */
		FString LastEyeId;

		/** The last frames' maps (render thread) */
		TRefCountPtr<IPooledRenderTarget> History;

		/** Frames written to History since it was created or started over (render thread) */
		uint32 HistoryFrames = 0;

		/** FMapCaptureFrame::FrameNumber of the capture last added to History (render thread) */
		uint64 HistoryFrameNumber = TNumericLimits<uint64>::Max();
	};

	/**
	 * Game thread. Whether an ICVFX camera's inner frustum reads a map of its own rather than the ViewPoint's: its eye is
	 * away from the ViewPoint's, or the two maps would hide different actors because the Outer Viewport Hide List or the
	 * camera's hide list has entries. Map nodes render and send a camera's map only when it needs one.
	 */
	DISPLAYCLUSTER_API bool NeedsCameraMap(const ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera);

	/**
	 * Game thread. Whether a map node sends an ICVFX camera's map this frame: seamless bloom and Inner Frustum are on, the
	 * camera renders its inner frustum, and it needs a map of its own. Render nodes read the camera's map on the frame after
	 * one is sent, as a frame-locked media source waits for a frame that never comes.
	 */
	DISPLAYCLUSTER_API bool IsCameraMapSent(const ADisplayClusterRootActor& InRootActor, UDisplayClusterICVFXCameraComponent& InCamera);

	/**
	 * Render thread. Sets the map the outer viewports of a viewport manager read their wide bloom from: a cube of scene
	 * color without pre-exposure, or nullptr to stop using one. The map is kept until it is replaced.
	 */
	DISPLAYCLUSTER_API void SetReceivedMap_RenderThread(IDisplayClusterViewportManagerProxy& InViewportManagerProxy, const TRefCountPtr<IPooledRenderTarget>& InMap);

	/** Render thread. As SetReceivedMap_RenderThread(), for the map at an ICVFX camera's eye that its inner frustum and tiles read. */
	DISPLAYCLUSTER_API void SetReceivedCameraMap_RenderThread(IDisplayClusterViewportManagerProxy& InViewportManagerProxy, const FString& InCameraId, const TRefCountPtr<IPooledRenderTarget>& InMap);
}
