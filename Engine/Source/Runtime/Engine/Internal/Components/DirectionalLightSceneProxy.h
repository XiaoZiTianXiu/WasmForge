// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LightSceneProxy.h"
#include "SceneInterface.h"
#include "SceneView.h"
#include "SceneManagement.h"

class UDirectionalLightComponent;

/**
 * The scene info for a directional light.
 *
 * The cascade shadow setup that used to live on this class has moved into the
 * Renderer module. See the loose helpers in Renderer/Private/ShadowSetup.cpp
 * and the cross-file declarations in Renderer/Private/ShadowRendering.h.
 */
class FDirectionalLightSceneProxy : public FLightSceneProxy
{
public:

	/** Control how the cascade size influence the shadow depth bias. */
	float ShadowCascadeBiasDistribution;

	/** Whether to occlude fog and atmosphere inscattering with screenspace blurred occlusion from this light. */
	bool bEnableLightShaftOcclusion;

	bool bUseInsetShadowsForMovableObjects;

	/**
	 * Controls how dark the occlusion masking is, a value of 1 results in no darkening term.
	 */
	float OcclusionMaskDarkness;

	/** Everything closer to the camera than this distance will occlude light shafts. */
	float OcclusionDepthRange;

	/**
	 * Can be used to make light shafts come from somewhere other than the light's actual direction.
	 * Will only be used when non-zero.
	 */
	FVector LightShaftOverrideDirection;

	/**
	 * Whether or not the light uses per pixel transmittance, driving the fact that should apply the simple transmittance computed on CPU during lighting pass.
	 * If per pixel transmittance is enabled, it should not be done to avoid double transmittance contribution (transmittance will be applied on GPU).
	 */
	bool bPerPixelTransmittanceEnabled;

	/**
	 * The luminance of the sun disk in space (function of the sun illuminance and solid angle)
	 */
	FLinearColor SunDiscOuterSpaceLuminance;

	/**
	 * The atmosphere transmittance from ground to current light direction.
	 */
	FLinearColor TransmittanceTowardSun;

	/**
	 * Radius of the whole scene dynamic shadow centered on the viewer, which replaces the precomputed shadows based on distance from the camera.
	 * A Radius of 0 disables the dynamic shadow.
	 */
	float WholeSceneDynamicShadowRadius;

	/**
	 * Number of cascades to split the view frustum into for the whole scene dynamic shadow.
	 * More cascades result in better shadow resolution and allow WholeSceneDynamicShadowRadius to be further, but add rendering cost.
	 */
	uint32 DynamicShadowCascades;

	/**
	 * Exponent that is applied to the cascade transition distances as a fraction of WholeSceneDynamicShadowRadius.
	 * An exponent of 1 means that cascade transitions will happen at a distance proportional to their resolution.
	 * A value greater than 1 brings transitions closer to the camera.
	 */
	float CascadeDistributionExponent;

	/** see UDirectionalLightComponent::CascadeTransitionFraction */
	float CascadeTransitionFraction;

	/** see UDirectionalLightComponent::ShadowDistanceFadeoutFraction */
	float ShadowDistanceFadeoutFraction;

	/** If greater than WholeSceneDynamicShadowRadius, a cascade will be created to support ray traced distance field shadows covering up to this distance. */
	float DistanceFieldShadowDistance;

	/** Forward lighting priority for the single slot available for a single directional light.*/
	int32 ForwardShadingPriority;

	/** Light source angle in degrees. */
	float LightSourceAngle;

	/** Light source angle in degrees. */
	float LightSourceSoftAngle;

	/** Shadow source angle factor. */
	float ShadowSourceAngleFactor;

	/** Determines how far shadows can be cast, in world units.  Larger values increase the shadowing cost. */
	float TraceDistance;

	uint32 bCastShadowsOnClouds : 1;
	uint32 bCastShadowsOnAtmosphere : 1;
	uint32 bCastCloudShadows : 1;
	float CloudShadowExtent;
	float CloudShadowStrength;
	float CloudShadowOnAtmosphereStrength;
	float CloudShadowOnSurfaceStrength;
	float CloudShadowDepthBias;
	float CloudShadowMapResolutionScale;
	float CloudShadowRaySampleCountScale;
	FLinearColor CloudScatteredLuminanceScale;
	uint32 bPerPixelAtmosphereTransmittance : 1;

	/** Initialization constructor. */
	ENGINE_API FDirectionalLightSceneProxy(const UDirectionalLightComponent* Component);

	void SetAtmosphereSunDiskColorScale(FLinearColor NewValue)
	{
		AtmosphereSunDiskColorScale = NewValue;
	}

	/** Accesses parameters needed for rendering the light. */
	ENGINE_API virtual void GetLightShaderParameters(FLightRenderParameters& LightParameters, uint32 Flags = 0) const override;

	virtual float GetLightSourceAngle() const override
	{
		return LightSourceAngle;
	}

	virtual float GetShadowSourceAngleFactor() const override
	{
		return ShadowSourceAngleFactor;
	}

	virtual float GetTraceDistance() const override
	{
		return TraceDistance;
	}

	virtual bool GetLightShaftOcclusionParameters(float& OutOcclusionMaskDarkness, float& OutOcclusionDepthRange) const override
	{
		OutOcclusionMaskDarkness = OcclusionMaskDarkness;
		OutOcclusionDepthRange = OcclusionDepthRange;
		return bEnableLightShaftOcclusion;
	}

	ENGINE_API virtual FVector GetLightPositionForLightShafts(FVector ViewOrigin) const override;

	// FLightSceneInfo interface.

	ENGINE_API virtual bool ShouldCreatePerObjectShadowsForDynamicObjects() const override;

	/** Whether this light should create CSM for dynamic objects only (mobile renderer) */
	virtual bool UseCSMForDynamicObjects() const override
	{
		return	FLightSceneProxy::ShouldCreatePerObjectShadowsForDynamicObjects()
				&& bUseWholeSceneCSMForMovableObjects
				&& WholeSceneDynamicShadowRadius > 0;
	}

	virtual int32 GetDirectionalLightForwardShadingPriority() const override
	{
		return ForwardShadingPriority;
	}

	ENGINE_API virtual bool GetPerObjectProjectedShadowInitializer(const FBoxSphereBounds& SubjectBounds, FPerObjectProjectedShadowInitializer& OutInitializer) const override;

	virtual void SetAtmosphereRelatedProperties(FLinearColor TransmittanceTowardSunIn, FLinearColor SunDiscOuterSpaceLuminanceIn) override
	{
		TransmittanceTowardSun = TransmittanceTowardSunIn;
		SunDiscOuterSpaceLuminance = SunDiscOuterSpaceLuminanceIn;
	}

	virtual FLinearColor GetOuterSpaceLuminance() const override
	{
		return SunDiscOuterSpaceLuminance;
	}

	virtual FLinearColor GetOuterSpaceIlluminance() const override
	{
		return GetColor();
	}

	virtual FLinearColor GetAtmosphereTransmittanceTowardSun() const override
	{
		return TransmittanceTowardSun;
	}

	virtual FLinearColor GetSunIlluminanceOnGroundPostTransmittance() const override
	{
		return GetOuterSpaceIlluminance() * GetAtmosphereTransmittanceTowardSun();
	}

	virtual bool GetPerPixelTransmittanceEnabled() const override
	{
		return bPerPixelTransmittanceEnabled;
	}

	virtual FLinearColor GetSunIlluminanceAccountingForSkyAtmospherePerPixelTransmittance() const override
	{
		if (IsUsedAsAtmosphereSunLight())
		{
			// We only apply transmittance in some cases. For instance if transmittance is evaluated per pixel, we do not apply it to the light illuminance.
			if (bPerPixelTransmittanceEnabled)
			{
				return FLinearColor(FVector(GetOuterSpaceIlluminance()));
			}
			else
			{
				return FLinearColor(FVector(GetOuterSpaceIlluminance() * GetAtmosphereTransmittanceTowardSun()));
			}
		}
		return GetColor();
	}

	virtual float GetSunLightHalfApexAngleRadian() const override
	{
		return 0.5f * LightSourceAngle * UE_PI / 180.0f; // LightSourceAngle is apex angle (angular diameter) in degree
	}


	virtual bool GetCastShadowsOnClouds()  const override
	{
		return bCastShadowsOnClouds;
	}
	virtual bool GetCastShadowsOnAtmosphere()  const override
	{
		return bCastShadowsOnAtmosphere;
	}
	virtual bool GetCastCloudShadows()  const override
	{
		return bCastCloudShadows;
	}
	virtual float GetCloudShadowExtent()  const override
	{
		return CloudShadowExtent;
	}
	virtual float GetCloudShadowMapResolutionScale()  const override
	{
		return CloudShadowMapResolutionScale;
	}
	virtual float GetCloudShadowRaySampleCountScale()  const override
	{
		return CloudShadowRaySampleCountScale;
	}
	virtual float GetCloudShadowStrength()  const override
	{
		return CloudShadowStrength;
	}
	virtual float GetCloudShadowOnAtmosphereStrength()  const override
	{
		return CloudShadowOnAtmosphereStrength;
	}
	virtual float GetCloudShadowDepthBias()  const override
	{
		return CloudShadowDepthBias;
	}
	virtual float GetCloudShadowOnSurfaceStrength()  const override
	{
		return CloudShadowOnSurfaceStrength;
	}
	virtual FLinearColor GetCloudScatteredLuminanceScale()  const override
	{
		return CloudScatteredLuminanceScale;
	}
	virtual bool GetUsePerPixelAtmosphereTransmittance()  const override
	{
		return bPerPixelAtmosphereTransmittance;
	}

private:

	void UpdateLightShaftOverrideDirection_RenderThread(FVector NewLightShaftOverrideDirection)
	{
		LightShaftOverrideDirection = NewLightShaftOverrideDirection;
	}
};
