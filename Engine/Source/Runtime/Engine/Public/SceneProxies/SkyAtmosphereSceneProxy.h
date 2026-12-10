// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EngineDefines.h"
#include "Rendering/SkyAtmosphereCommonData.h"
#include "UObject/StrongObjectPtr.h"

struct FSkyAtmosphereDynamicState;
class FTexture;
class UTexture2D;
class FSkyAtmosphereRenderSceneInfo;
class USkyAtmosphereComponent;

////////////////////////////////////////////////////////////////////////////////////////////////////

/** Represents a USkyAtmosphereComponent to the rendering thread. */
class FSkyAtmosphereSceneProxy
{
public:

	// Initialization constructor.
	ENGINE_API FSkyAtmosphereSceneProxy(const USkyAtmosphereComponent* InComponent);
	ENGINE_API FSkyAtmosphereSceneProxy(const FSkyAtmosphereDynamicState& Ds);
	ENGINE_API ~FSkyAtmosphereSceneProxy();

	FLinearColor GetSkyLuminanceFactor() const { return SkyLuminanceFactor; }
	FLinearColor GetSkyAndAerialPerspectiveLuminanceFactor() const { return SkyAndAerialPerspectiveLuminanceFactor; }
	float GetAerialPespectiveViewDistanceScale() const { return AerialPespectiveViewDistanceScale; }
	float GetHeightFogContribution() const { return HeightFogContribution; }
	float GetAerialPerspectiveStartDepthKm() const { return AerialPerspectiveStartDepthKm; }
	float GetTraceSampleCountScale() const { return TraceSampleCountScale; }

	const FAtmosphereSetup& GetAtmosphereSetup() const { return AtmosphereSetup; }

	bool IsHoldout() const { return bHoldout; }
	bool IsRenderedInMainPass() const { return bRenderInMainPass; }

	void UpdateTransform(const FTransform& ComponentTransform, uint8 TranformMode) { AtmosphereSetup.UpdateTransform(ComponentTransform, TranformMode); }
	void ApplyWorldOffset(const FVector3f& InOffset) { AtmosphereSetup.ApplyWorldOffset((FVector)InOffset); }

	ENGINE_API FVector GetAtmosphereLightDirection(int32 AtmosphereLightIndex, const FVector& DefaultDirection) const;

	bool bStaticLightingBuilt;
	FSkyAtmosphereRenderSceneInfo* RenderSceneInfo;

	/**
	 * Rendering thread: the cooked LUTs' current texture resources (USkyAtmosphereComponent::SetCookedLUTs), read from the
	 * textures at each call so a rebuilt resource is picked up. False unless r.SkyAtmosphere.UseCookedLUTs was 1 when the proxy
	 * was created and both textures have an initialized resource.
	 */
	ENGINE_API bool GetCookedLUTs(const FTexture*& OutTransmittanceLut, const FTexture*& OutMultiScatteredLuminanceLut) const;
private:

	FAtmosphereSetup AtmosphereSetup;

	FLinearColor SkyLuminanceFactor;
	FLinearColor SkyAndAerialPerspectiveLuminanceFactor;
	float AerialPespectiveViewDistanceScale;
	float HeightFogContribution;
	float AerialPerspectiveStartDepthKm;
	float TraceSampleCountScale;
	bool bHoldout;
	bool bRenderInMainPass;

	bool OverrideAtmosphericLight[NUM_ATMOSPHERE_LIGHTS];
	FVector OverrideAtmosphericLightDirection[NUM_ATMOSPHERE_LIGHTS];

	/** The cooked LUT textures, held for the proxy's lifetime; null unless both were set and r.SkyAtmosphere.UseCookedLUTs was 1 */
	TStrongObjectPtr<UTexture2D> CookedTransmittanceLut;
	TStrongObjectPtr<UTexture2D> CookedMultiScatteredLuminanceLut;

	friend class FSkyAtmosphereStateStreamImpl;
};

////////////////////////////////////////////////////////////////////////////////////////////////////
