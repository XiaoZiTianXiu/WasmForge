// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	LocalLightSceneProxy.h: Local light scene info definition.
=============================================================================*/

#pragma once

#include "LightSceneProxy.h"

class ULocalLightComponent;
struct FLocalLightSceneProxyDesc;

/** The parts of the point light scene info that aren't dependent on the light policy type. */
class FLocalLightSceneProxy : public FLightSceneProxy
{
public:

	/** The light radius. */
	float Radius;

	/** One over the light's radius. */
	float InvRadius;

	/** Initialization constructors. */
	FLocalLightSceneProxy(const ULocalLightComponent* Component);
	ENGINE_API FLocalLightSceneProxy(const FLocalLightSceneProxyDesc& LightDesc);

	//~Begin FLightSceneProxy Interface
	ENGINE_API virtual float GetMaxDrawDistance() const final override;
	ENGINE_API virtual float GetFadeRange() const final override;
	ENGINE_API virtual float GetRadius() const override;
	ENGINE_API virtual bool AffectsBounds(const FBoxSphereBounds& Bounds) const override;
	ENGINE_API virtual bool GetScissorRect(FIntRect& ScissorRect, const FSceneView& View, const FIntRect& ViewRect) const override;
	ENGINE_API virtual bool SetScissorRect(FRHICommandList& RHICmdList, const FSceneView& View, const FIntRect& ViewRect, FIntRect* OutScissorRect = nullptr) const override;
	ENGINE_API virtual FSphere GetBoundingSphere() const;
	ENGINE_API virtual float GetEffectiveScreenRadius(const FViewMatrices& ShadowViewMatrices, const FIntPoint& CameraViewRectSize) const override;
	ENGINE_API virtual bool GetPerObjectProjectedShadowInitializer(const FBoxSphereBounds& SubjectBounds, class FPerObjectProjectedShadowInitializer& OutInitializer) const override;
	ENGINE_API virtual bool IsLocalLight() const override;
	//~End FLightSceneProxy Interface

	/**
	 * Called on the light scene info after it has been passed to the rendering thread to update the rendering thread's cached info when
	 * the light's radius changes.
	 */
	UE_DEPRECATED(5.9, "Use ULightComponent::UpdateProxy(...) so the change is registered with FSceneLightInfoUpdates and FGPUScene's cached LightDataArray stays in sync.")
	void UpdateRadius_GameThread(float Radius);

	/** Updates the light scene info's radius from the component. */
	ENGINE_API void UpdateRadius(float ComponentRadius);

	virtual FVector GetPerObjectProjectedShadowProjectionPoint(const FBoxSphereBounds& SubjectBounds) const;

	/**
	 * UE59 web: on a WebGPU SM5 shader platform, which cannot render one-pass cube shadows (no vertex-shader layer output),
	 * adds one spot-like perspective shadow per cube face instead (6 for a point light, 5 for a rect light's front
	 * hemisphere). Returns false and adds nothing on every other platform, and when r.Shadow.WebGPU.CubeFaceShadows is 0.
	 */
	ENGINE_API bool GetCubeFaceShadowInitializers(const FSceneViewFamily& ViewFamily, bool bFrontHemisphereOnly, TArray<FWholeSceneProjectedShadowInitializer, TInlineAllocator<6> >& OutInitializers) const;

protected:

	float MaxDrawDistance;
	float FadeRange;
	float InverseExposureBlend;
};