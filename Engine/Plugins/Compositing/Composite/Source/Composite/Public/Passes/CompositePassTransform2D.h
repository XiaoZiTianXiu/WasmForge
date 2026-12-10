// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBase.h"
#include "Passes/CompositeTransform2D.h"

#include "CompositePassTransform2D.generated.h"

#define UE_API COMPOSITE_API

/** Primary scale calculation mode. */
UENUM(BlueprintType)
enum class ECompositePassScaleMode : uint8
{
	/** Disabled */
	None,

	/** Automatically derive aspect ratio from the parent layer media texture & composite actor camera. */
	Automatic,

	/** Scale based on the difference between container & content aspect ratios. */
	AspectRatio,

	/** Remove black bar padding by specifying pixels to crop on each axis. */
	Unpad,

	/** Manually define the scale factor.*/
	Manual,
};

/** Profile of the crop-edge feather: how coverage falls from fully opaque (inside) to transparent (at the crop edge). */
UENUM(BlueprintType)
enum class ECompositeCropFalloff : uint8
{
	/** Straight ramp — even, predictable fade. */
	Linear,

	/** Eased S-curve (smoothstep) — gentle at both ends. */
	Smooth,

	/** Soft, photographic roll-off (Gaussian). The default; matches the legacy look. */
	Gaussian,

	/** Sharp — opaque almost to the edge, then a thin rapid fade. */
	Exponential,
};

// The shader (CompositeTransform2D.usf) selects the feather profile by branching on these raw integer
// values (0/1/3, with 2=Gaussian as the safe default/else). Reordering the enum for UI reasons would
// silently remap the rendered falloff, so pin the contract here — a mismatch becomes a build error, not
// a visual regression. CycleCropFalloff also relies on Exponential being the last enumerator.
static_assert(static_cast<uint8>(ECompositeCropFalloff::Linear) == 0, "Shader CropFalloff contract: Linear must be 0");
static_assert(static_cast<uint8>(ECompositeCropFalloff::Smooth) == 1, "Shader CropFalloff contract: Smooth must be 1");
static_assert(static_cast<uint8>(ECompositeCropFalloff::Gaussian) == 2, "Shader CropFalloff contract: Gaussian must be 2 (the shader's else/default)");
static_assert(static_cast<uint8>(ECompositeCropFalloff::Exponential) == 3, "Shader CropFalloff contract: Exponential must be 3 and remain the last enumerator");

/** Translates, rotates, scales, mirrors and crops the layer input in UV space. */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew, CollapseCategories, meta=(DisplayName="Transform 2D"))
class UCompositePassTransform2D : public UCompositePassBase
{
	GENERATED_BODY()

public:
	/** Constructor */
	UE_API UCompositePassTransform2D(const FObjectInitializer& ObjectInitializer);

	/** Destructor */
	UE_API ~UCompositePassTransform2D();

	/** Allocate a render-thread proxy containing the evaluated transform and crop settings. */
	UE_API virtual FCompositeCorePassProxy* GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

	/** Return whether the enabled pass has a non-identity transform or a visible crop effect. */
	UE_API virtual bool GetIsActive() const override;

	/** Calculate the final texture UV scale. */
	UFUNCTION(BlueprintCallable, Category = "Composite")
	UE_API FVector2f CalculateScale() const;

	/**
	 * Aspect ratio (width/height) used for the shader's rotation correction. Prefers the composite camera's
	 * display aspect (which folds in the filmback sensor aspect and anamorphic squeeze); falls back to the
	 * owning plate layer's raw texture pixel aspect, or 1 when neither is available.
	 */
	UFUNCTION(BlueprintCallable, Category = "Composite")
	UE_API float CalculatePlateAspectRatio() const;

	/** Evaluate a value-only snapshot for rendering, editor geometry, and picking. */
	UE_API UE::Composite::FTransform2D GetTransform() const;

	/** Mirror horizontally, switching to Manual scale mode while preserving the current scale. */
	UFUNCTION(BlueprintCallable, Category = "Composite")
	UE_API void FlipHorizontal();

	/** Mirror vertically, switching to Manual scale mode while preserving the current scale. */
	UFUNCTION(BlueprintCallable, Category = "Composite")
	UE_API void FlipVertical();

	/** Get whether manual scaling is uniform. */
	UFUNCTION(BlueprintGetter)
	UE_API bool GetEnableUniformManualScale() const { return bEnableUniformManualScale; }

	/** Set whether manual scaling is uniform and refresh the editor proxy from the current average magnitude. */
	UFUNCTION(BlueprintSetter)
	UE_API void SetEnableUniformManualScale(bool InValue);

	/** Get the current average scale magnitude, independent of axis flips and the uniform editing toggle. */
	UFUNCTION(BlueprintGetter)
	UE_API float GetUniformManualScale() const { return (FMath::Abs(ManualScale.X) + FMath::Abs(ManualScale.Y)) * 0.5f; }

	/** Set the uniform scale magnitude, rescaling both axes proportionally while preserving their signs. */
	UFUNCTION(BlueprintSetter)
	UE_API void SetUniformManualScale(float InValue);

	/** Get the per-axis manual scale. */
	UFUNCTION(BlueprintGetter)
	UE_API FVector2f GetManualScale() const { return ManualScale; }

	/** Set the per-axis manual scale, clamping magnitudes while preserving flips. */
	UFUNCTION(BlueprintSetter)
	UE_API void SetManualScale(FVector2f InValue);

	/** Ensures Manual scale mode, capturing the current effective scale into ManualScale so the displayed scale is preserved. No-op if already Manual. */
	UE_API void EnsureManualScaleMode();

	/** Minimum per-axis manual scale magnitude, shared by the pass and viewport gizmo. */
	static constexpr float MinManualScale = 0.01f;

	/** Maximum per-axis manual scale magnitude, shared by the pass and viewport gizmo. */
	static constexpr float MaxManualScale = 100.0f;

public:
	/** 2D translation offset in normalized viewport coordinates. Y > 0 moves the image up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	FVector2f Translation;

	/** Counter-clockwise rotation in degrees. Unbounded so a Level Sequence can animate multiple full turns (e.g. a 10x spin); the slider drag range stays at +/-360. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (UIMin="-360.0", UIMax="360.0"))
	float RotationAngle;

	/** How to scale-fit the video content into the camera viewport. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	ECompositePassScaleMode ScaleMode;

	/** Container (source) aspect ratio, as width:height (e.g. 16:9). Automatic derives this from the plate texture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (EditCondition = "ScaleMode == ECompositePassScaleMode::AspectRatio", EditConditionHides))
	FVector2f ContainerAspectRatio;

	/** Content (target) aspect ratio, typically matching the cine camera, as width:height (e.g. 16:9). Automatic derives this from the camera component. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (EditCondition = "ScaleMode == ECompositePassScaleMode::AspectRatio", EditConditionHides))
	FVector2f ContentAspectRatio;

	/** How to resolve aspect ratio mismatch. Scales only the mismatched axis, or both axes equally. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (EditCondition = "ScaleMode == ECompositePassScaleMode::Automatic || ScaleMode == ECompositePassScaleMode::AspectRatio", EditConditionHides))
	bool bScaleSingleAxis;

	/** Pixels of black bar padding to crop from each side, per axis. For example, (656, 0) removes 656px of pillarbox from left and right. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (EditCondition = "ScaleMode == ECompositePassScaleMode::Unpad", EditConditionHides, ClampMin = "0", UIMax = "500"))
	FIntPoint UnpadPixels;

	/** When enabled, Manual mode uses a single uniform scale for both axes. Disable to scale X and Y independently. */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetEnableUniformManualScale, BlueprintSetter = SetEnableUniformManualScale, Category = "Composite", meta = (EditCondition = "ScaleMode == ECompositePassScaleMode::Manual", EditConditionHides, DisplayName = "Uniform Scale"))
	bool bEnableUniformManualScale;

	/**
	 * Uniform manual scale factor. Values > 1 zoom in, values < 1 zoom out. A derived proxy over ManualScale
	 * (the source of truth), so deliberately NOT Interp: keyframing this would drift from ManualScale and be
	 * silently ignored at render time. Animate ManualScale instead.
	 */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetUniformManualScale, BlueprintSetter = SetUniformManualScale, Category = "Composite", meta = (EditCondition = "ScaleMode == ECompositePassScaleMode::Manual && bEnableUniformManualScale", EditConditionHides, DisplayName = "Manual Scale", ClampMin = "0.01", ClampMax = "100.0"))
	float UniformManualScale;

	/** Manual scale factor per axis. Values > 1 zoom in, values < 1 zoom out. Magnitudes are clamped by the setter and during UV scale calculation. */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetManualScale, BlueprintSetter = SetManualScale, Interp, Category = "Composite", meta = (EditCondition = "ScaleMode == ECompositePassScaleMode::Manual && !bEnableUniformManualScale", EditConditionHides))
	FVector2f ManualScale;

	/** Automatically remove overscan by reading the camera's overscan value. */
	UPROPERTY(BlueprintReadWrite, Category = "Composite")
	bool bRemoveOverscan;

	/** Normalized pivot point for rotation and scale. (0.5, 0.5) = viewport center. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	FVector2f Pivot;

	/**
	 * Crops the image to a rectangular region, making everything outside it transparent so
	 * underlying layers show through at merge (a soft-edged garbage matte). Use the viewport
	 * edge handles, or the Crop Insets / Crop Softness controls under Advanced. When off, samples
	 * outside the source frame clamp to the edge pixels instead of becoming transparent.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (DisplayName = "Crop"))
	bool bCropToFrame;

	/**
	 * How far each side is cropped inward, as a fraction of the frame (0 = no crop, 0.5 = half).
	 * X = Left, Y = Top, Z = Right, W = Bottom.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", AdvancedDisplay, meta = (EditCondition = "bCropToFrame", ClampMin = "0.0", ClampMax = "1.0"))
	FVector4f CropInsets;

	/**
	 * Softness (feather) of each cropped edge, as a fraction of frame height — aspect-corrected so
	 * the falloff looks even on all sides. 0 = hard (anti-aliased) edge. X = Left, Y = Top, Z = Right, W = Bottom.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", AdvancedDisplay, meta = (EditCondition = "bCropToFrame", ClampMin = "0.0", UIMax = "0.5", ClampMax = "1.0"))
	FVector4f CropSoftnessPerSide;

	/** Shape of the crop-edge feather's roll-off from opaque to transparent. Only affects feathered (soft) edges. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay, meta = (EditCondition = "bCropToFrame", DisplayName = "Crop Falloff"))
	ECompositeCropFalloff CropFalloff;

	/**
	 * When the transform shrinks the image, generate a mip chain for the input and sample it
	 * anisotropically so minified content is properly area-filtered instead of shimmering.
	 * Costs one input copy + mip generation per frame, only while actually minifying.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay, meta = (DisplayName = "Mip Filtering"))
	bool bMipFilter;

#if WITH_EDITOR
	/** Apply scale setters and refresh the uniform-scale proxy after property edits. */
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	/** Return the plate texture size from the owning plate layer, or ZeroValue if unavailable. */
	FIntVector2 GetPlateTextureSize() const;
};

namespace UE
{
	namespace Composite
	{
		namespace Private
		{
			using namespace CompositeCore;

			/** Render-thread proxy for the 2D transform pass. Applies scale, rotation, and translation around a configurable pivot in UV space. */
			class FTransform2DPassProxy : public FCompositeCorePassProxy
			{
			public:
				IMPLEMENT_COMPOSITE_PASS(FTransform2DPassProxy);

				/** Construct the proxy with its input declarations. */
				using FCompositeCorePassProxy::FCompositeCorePassProxy;

				/** Adds the 2D transform RDG pass; bilinear-resamples the input with the full affine transform and returns the transformed output. */
				FPassTexture Add(FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPassInputArray& Inputs, const FPassContext& PassContext) const override;

				/** Evaluated sampling transform. */
				FTransform2D Transform;

				/** When true, out-of-frame samples are made transparent instead of clamping to edge texels. */
				bool bCropToFrame = true;

				/** Per-side crop insets in frame UV fractions: X=Left, Y=Top, Z=Right, W=Bottom. */
				FVector4f CropInsets = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);

				/** Per-side crop feather, as a fraction of frame height: X=Left, Y=Top, Z=Right, W=Bottom. 0 = hard anti-aliased edge. */
				FVector4f CropSoftnessPerSide = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);

				/** Shape of the feather roll-off (see ECompositeCropFalloff). */
				ECompositeCropFalloff CropFalloff = ECompositeCropFalloff::Gaussian;

				/** When minifying, copy the input into a mipped texture, generate its chain, and sample anisotropically. */
				bool bMipFilter = true;
			};
		}
	}
}

#undef UE_API
