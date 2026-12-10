// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/SceneComponent.h"
#include "GaussianSplat.h"

#include "GaussianSplatComponent.generated.h"

#define UE_API GAUSSIANSPLAT_API

class IGaussianSplatRenderer;

UCLASS(BlueprintType, PrioritizeCategories = "GaussianSplat", meta = (Valkyrie_DevelopmentStatus = "Experimental", UEFN_DevelopmentStatus = "Experimental"))
class UGaussianSplatComponent : public USceneComponent
{
	GENERATED_UCLASS_BODY()

public:

	UPROPERTY(EditAnywhere, Category = "GaussianSplat")
	TObjectPtr<UGaussianSplat> Asset;

	UPROPERTY(EditAnywhere, Category = "GaussianSplat", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PointScaleFactor;

	UPROPERTY(EditAnywhere, Category = "GaussianSplat", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OpacityScale;

	/**
	 * Option to preserve original SDR splats colors by inverting UE's tonemapper filmic tone curve.
	 * 
	 * The filmic curve inversion (with default blue correction) is approximated with a pre-baked LUT.
	 * Note that the more accurate standard ACES 2.0 inversion is not yet supported.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", meta = (DisplayName = "Invert UE Tone Curve"))
	bool bInvertToneCurve;

	// 0 leaves the splat color untouched; 1 applies the full LUT inverse.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", AdvancedDisplay, meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0", EditCondition = "bInvertToneCurve", EditConditionHides))
	float InverseToneCurveStrength;

	// When enabled, the tone-curve inversion also undoes UE's default expand-gamut step.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GaussianSplat", AdvancedDisplay, meta = (DisplayName = "Invert Default Expand Gamut", EditCondition = "bInvertToneCurve", EditConditionHides))
	bool bInvertExpandGamut;

public:

	UE_API bool HasValidSplatData() const;

	//~ Begin UActorComponent interface
	UE_API virtual void OnRegister() override;
	UE_API virtual void OnUnregister() override;
	//~ End UActorComponent interface

private:
	/** The renderer chosen at OnRegister; cleared on OnUnregister. Lifetime owned by the renderer's module. */
	IGaussianSplatRenderer* ActiveRenderer = nullptr;
};

#undef UE_API
