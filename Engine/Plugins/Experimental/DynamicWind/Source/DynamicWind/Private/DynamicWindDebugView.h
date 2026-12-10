// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"
#include "RenderGraphFwd.h"

#if UE_ENABLE_DEBUG_DRAWING

class FDynamicWindTransformProvider;

/**
 * True while the occupancy overlay is on. The provider polls this to decide whether the external-volume
 * occupancy mask has to survive past the simulation passes: the overlay draws during post processing, so
 * a transient mask would already be gone by then.
 */
bool IsDynamicWindDebugOccupancyViewEnabled();

/** True while the instance-state overlay is on. The provider then runs the debug pipeline permutations and keeps
 *  the per-instance outcome buffer alive for the post-process draw. */
bool IsDynamicWindDebugInstanceStateViewEnabled();

class FDynamicWindDebugViewExtension : public FSceneViewExtensionBase
{
public:
	FDynamicWindDebugViewExtension(const FAutoRegister& AutoRegister);
	virtual ~FDynamicWindDebugViewExtension();

	virtual void SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled) override;

	FScreenPassTexture PostProcessPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FPostProcessMaterialInputs& InOutInputs);

	static void Init()
	{
		Instance = FSceneViewExtensions::NewExtension<FDynamicWindDebugViewExtension>();
	}

	static void Shutdown()
	{
		Instance = nullptr;
	}

private:
	void RenderForceArrows(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider);
	void RenderForceHistoryVolumes(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider);
	void RenderCullVolumes(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider, bool bDrawPairing, bool bDrawPromotion);
	void RenderForceHistoryGraphs(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider, int32 DetailMode);
	void RenderVolumeArrows(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider);
	void RenderInstanceRings(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider);
	void RenderInstanceStates(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider);

	void RenderExternalOccupancyVolume(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider);
	void RenderFocusBoneGizmos(FRDGBuilder& GraphBuilder, const FSceneView& View, const struct FScreenPassRenderTarget& Output, FDynamicWindTransformProvider& Provider);

	inline static TSharedPtr<FDynamicWindDebugViewExtension, ESPMode::ThreadSafe> Instance;
	FDelegateHandle EnginePreExitHandle;
};

#endif
