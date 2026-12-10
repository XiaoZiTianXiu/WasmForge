// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBase.h"
#include "CompositePassChromaticAberration.generated.h"

UENUM(BlueprintType)
enum class ECompositeChromaticQuality : uint8
{
	/** 8 wavelength samples per pixel. Fastest; large spreads may reveal sampling bands or noise. */
	Low UMETA(DisplayName = "Low (8 Samples)"),
	/** 16 wavelength samples per pixel. Balanced quality and GPU cost. */
	Medium UMETA(DisplayName = "Medium (16 Samples)"),
	/** 64 wavelength samples per pixel. Smoothest; evaluates four times as many samples as Medium. */
	High UMETA(DisplayName = "High (64 Samples)"),
};

/** Separate colors toward the image edges, with optional custom RGB shifts. Expects premultiplied RGB. */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew, CollapseCategories, meta = (DisplayName = "Chroma Ab"))
class UCompositePassChromaticAberration : public UCompositePassBase
{
	GENERATED_BODY()
public:
	COMPOSITE_API UCompositePassChromaticAberration(const FObjectInitializer& ObjectInitializer);
	COMPOSITE_API virtual bool GetIsActive() const override;
	COMPOSITE_API virtual FCompositeCorePassProxy* GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

	/** Color separation strength. Negative values reverse the direction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "-100", ClampMax = "100", UIMin = "-25", UIMax = "25"))
	float Amount = 2.0f;

	/** Reduce color separation near Center. Higher values give stronger protection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1"))
	float CenterFalloff = 0.0f;

	/** Replace natural dispersion with custom RGB shifts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", meta = (DisplayName = "Custom Color Shifts"))
	bool bCustomColorShifts = false;

	/** Red offset multiplied by Amount. Positive results move outward; negative results move inward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "-4", ClampMax = "4", UIMin = "-2", UIMax = "2", EditCondition = "bCustomColorShifts", EditConditionHides))
	float RedShift = -0.5f;

	/** Green offset multiplied by Amount. Positive results move outward; negative results move inward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "-4", ClampMax = "4", UIMin = "-2", UIMax = "2", EditCondition = "bCustomColorShifts", EditConditionHides))
	float GreenShift = 0.0f;

	/** Blue offset multiplied by Amount. Positive results move outward; negative results move inward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "-4", ClampMax = "4", UIMin = "-2", UIMax = "2", EditCondition = "bCustomColorShifts", EditConditionHides))
	float BlueShift = 0.5f;

	/** Higher quality reduces bands and noise at greater GPU cost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite")
	ECompositeChromaticQuality Quality = ECompositeChromaticQuality::Medium;

	/** Reduce sampling bands with noise that changes each frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite")
	bool bTemporalDither = true;

	/** Show the dispersion curve and color-spread preview. Included in rendered output. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay)
	bool bDebugOverlay = false;

	/** Show RGB spread curves instead of the white-line preview. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay, meta = (DisplayName = "RGB Spread Graph", EditCondition = "bDebugOverlay", EditConditionHides))
	bool bDebugSpreadGraph = false;

	/** Set the debug preview's range in reference pixels. Smaller values zoom in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay, meta = (DisplayName = "Preview Range", ClampMin = "1", ClampMax = "1000", UIMin = "10", UIMax = "250", EditCondition = "bDebugOverlay"))
	int32 PreviewRange = 100;

	/** Position with zero radial color separation. Uses normalized image coordinates: (0,0) is top-left, (1,1) is bottom-right, and (0.5,0.5) is the image center. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", AdvancedDisplay, meta = (ClampMin = "0", ClampMax = "1"))
	FVector2D Center = FVector2D(0.5, 0.5);

	/** Debug panel opacity: 0 hides the panel and 1 makes it opaque. Enable Debug Overlay to adjust this setting. Does not change the aberration strength. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", AdvancedDisplay, meta = (ClampMin = "0", ClampMax = "1", EditCondition = "bDebugOverlay"))
	float OverlayOpacity = 0.85f;
};

namespace UE::Composite::Private
{
	using namespace CompositeCore;
	/** Shared CPU data drives the effect and the diagnostic graph. Weights are approximate RGB responses. */
	struct FCompositeChromaticSpectrum
	{
		static constexpr int32 MaxSamples = 64;
		static constexpr int32 LUTSize = 129;
		static constexpr int32 SpreadSize = 257;
		int32 NumSamples = 16;
		// xyz: per-channel normalized weights; w: signed corner displacement at a 1920px image width.
		FVector4f Samples[MaxSamples];
		// Raw RGB response and displacement on a finer wavelength grid, for stratified jitter.
		FVector4f LUT[LUTSize];
		FVector4f Spread[SpreadSize];
		float MaterialCurve[LUTSize] = {};
		FCompositeChromaticSpectrum()
		{
			for (FVector4f& Sample : Samples) { Sample = FVector4f(0, 0, 0, 0); }
			for (FVector4f& Sample : LUT) { Sample = FVector4f(0, 0, 0, 0); }
			for (FVector4f& Sample : Spread) { Sample = FVector4f(0, 0, 0, 0); }
		}
		FVector2f MaterialCurveRange = FVector2f(0, 1);
		float SpreadExtent = 100.0f;
		uint32 SpreadClippedSides = 0;
		float MaxDisplacement = 1.0f;
		bool bIdentity = true;
	};

	class FCompositePassChromaticAberrationProxy : public FCompositeCorePassProxy
	{
	public:
		IMPLEMENT_COMPOSITE_PASS(FCompositePassChromaticAberrationProxy);
		using FCompositeCorePassProxy::FCompositeCorePassProxy;
		FPassTexture Add(FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPassInputArray& Inputs, const FPassContext& PassContext) const override;
		FCompositeChromaticSpectrum BuildSpectrum() const;
		static double RefractiveIndex(double WavelengthNm);

		float Amount = 2.0f;
		float CenterFalloff = 0.0f;
		bool bCustomColorShifts = false;
		ECompositeChromaticQuality Quality = ECompositeChromaticQuality::Medium;
		FVector3f CustomShift = FVector3f(-0.5f, 0.0f, 0.5f);
		FVector2f Center = FVector2f(0.5f, 0.5f);
		bool bDebugOverlay = false;
		bool bDebugSpreadGraph = false;
		int32 PreviewRange = 100;
		bool bTemporalDither = true;
		float OverlayOpacity = 0.85f;
	};
}
