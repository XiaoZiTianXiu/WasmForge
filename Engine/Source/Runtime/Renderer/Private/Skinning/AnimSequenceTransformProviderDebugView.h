// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"

#if UE_ENABLE_DEBUG_DRAWING

class FAnimSequenceTransformProvider;

bool IsAnimSequenceTransformProviderDebugViewEnabled();
bool IsAnimSequenceTransformProviderBoundsCaptureEnabled();

struct FPostProcessMaterialInputs;
struct FScreenPassRenderTarget;
struct FScreenPassTexture;

/**
 * Debug overlay for the anim sequence transform provider: sequence upload residency, the per-frame
 * upload bitmask, streaming events over time and in-flight bounds readbacks.
 *
 * All history lives here rather than on the provider so the shipping path carries no debug state.
 */
class FAnimSequenceTransformProviderDebugView : public FSceneViewExtensionBase
{
public:
	FAnimSequenceTransformProviderDebugView(const FAutoRegister& AutoRegister);
	virtual ~FAnimSequenceTransformProviderDebugView();

	virtual void SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled) override;

	FScreenPassTexture PostProcessPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& InOutInputs);

	static void Init()
	{
		Instance = FSceneViewExtensions::NewExtension<FAnimSequenceTransformProviderDebugView>();
	}

	static void Shutdown()
	{
		Instance = nullptr;
	}

private:
	struct FProviderAccess;

	void CaptureHistory(const FAnimSequenceTransformProvider& Provider);
	void Draw(FCanvas& Canvas, const FSceneView& View, const FAnimSequenceTransformProvider& Provider);

	inline static TSharedPtr<FAnimSequenceTransformProviderDebugView, ESPMode::ThreadSafe> Instance;
	FDelegateHandle EnginePreExitHandle;
};

#endif
