// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"
#include "Containers/SortedMap.h"
#include "Containers/SortedSet.h"

class UGaussianSplatComponent;
class FGaussianSplatRenderProxy;
class FGaussianSplatViewExtension;
struct FScreenPassRenderTarget;

#define UE_API GAUSSIANSPLATSCENEVIEWEXTENSION_API

/**
 * Source of splats with no UGaussianSplatComponent behind them, e.g. a Niagara emitter converting its particles.
 * Broadcast on the render thread once per rendered view from inside the splat post process pass, after the frame's
 * simulation work has been submitted, so a source can add passes to the graph before appending the proxies to draw.
 *
 * Appended proxies are read until the splat pass for the view has been set up, on the same call stack, so sources
 * should own them persistently. Bind with CreateSP: the binding expires with the shared object and that is the only
 * deregistration, so everything the bound function reads must be destroyed on the render thread or be kept alive
 * by that object.
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnCollectGaussianSplatProxies, FRDGBuilder&, const FSceneView&, TArray<const FGaussianSplatRenderProxy*>&);

namespace GaussianSplat
{
	/** Binds a source to the splat renderer of World. Callable from the game thread or a game thread task; no-op for worlds without one. */
	UE_API void RegisterExternalProxySource(UWorld* World, FOnCollectGaussianSplatProxies::FDelegate&& Source);

	/** The splat renderer of World, or null if it has none. Not exported; callers in other modules use the entry points above. */
	FGaussianSplatViewExtension* FindViewExtension(UWorld* World);
}

class FGaussianSplatViewExtension : public FWorldSceneViewExtension
{
public:
	FGaussianSplatViewExtension(const FAutoRegister& AutoRegister, UWorld* InWorld);
	~FGaussianSplatViewExtension();

	virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override;
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled) override;
	// Place before default Post-Process Scene View Extensions, so that extensions such as Color Correct Regions can modify the result
	virtual int32 GetPriority() const override { return 1; }

	void RegisterComponent(const UGaussianSplatComponent* InComponent);
	void UnregisterComponent(const UGaussianSplatComponent* InComponent);
	void AddExternalProxySource(FOnCollectGaussianSplatProxies::FDelegate&& InSource);

protected:
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;

	FScreenPassTexture PostProcessPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& InOutInputs);
	void Render(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, FRDGTexture* SceneDepthTexture, FRDGTexture* SceneVelocityTexture);

private:
	TArray<const UGaussianSplatComponent*> RegisteredComponents;
	TSortedSet<uint32> Components_GameThread;
	TSortedMap<uint32, TUniquePtr<FGaussianSplatRenderProxy>> RenderProxy_RenderThread;
	FOnCollectGaussianSplatProxies ExternalProxySources_RenderThread;
};

#undef UE_API
