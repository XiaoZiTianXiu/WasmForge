// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBase.h"
#include "CoreTypes.h"
#include "Math/IntPoint.h"
#include "Passes/CompositeCorePassProxy.h"
#include "UObject/ObjectMacros.h"

#include "CompositePassResample.generated.h"

#define UE_API COMPOSITE_API

/** Resampling filter used when scaling an image up or down. */
UENUM(BlueprintType)
enum class ECompositeResamplingFilter : uint8
{
	/** Selects the nearest pixel, producing hard, blocky edges. */
	Point,

	/** Averages pixels over the source area without ringing. */
	Box,

	/** Smooth filtering with a soft result. */
	Bilinear,

	/** Sharper than Bilinear, with mild ringing around edges. */
	BicubicCatmullRom UMETA(DisplayName = "Bicubic (Catmull-Rom)"),

	/** Soft filtering that blurs image detail. */
	BicubicBSpline UMETA(DisplayName = "Bicubic (B-Spline)"),

	/** Sharp filtering with stronger ringing around high-contrast edges. */
	Lanczos3,

	/** Keep last: used by the shader permutation dimension and its compile-time contract. */
	Count UMETA(Hidden),
};

// CompositeResample.usf selects its kernel by branching on these raw integer values. Reordering the
// enum for UI reasons would silently swap which filter each name renders, so pin the contract here --
// a mismatch becomes a build error rather than a visual regression.
static_assert(static_cast<uint8>(ECompositeResamplingFilter::Point) == 0, "Shader RESAMPLE_FILTER contract: Point must be 0");
static_assert(static_cast<uint8>(ECompositeResamplingFilter::Box) == 1, "Shader RESAMPLE_FILTER contract: Box must be 1");
static_assert(static_cast<uint8>(ECompositeResamplingFilter::Bilinear) == 2, "Shader RESAMPLE_FILTER contract: Bilinear must be 2");
static_assert(static_cast<uint8>(ECompositeResamplingFilter::BicubicCatmullRom) == 3, "Shader RESAMPLE_FILTER contract: BicubicCatmullRom must be 3");
static_assert(static_cast<uint8>(ECompositeResamplingFilter::BicubicBSpline) == 4, "Shader RESAMPLE_FILTER contract: BicubicBSpline must be 4");
static_assert(static_cast<uint8>(ECompositeResamplingFilter::Lanczos3) == 5, "Shader RESAMPLE_FILTER contract: Lanczos3 must be 5");

/** How the intermediate (degraded) resolution is specified. */
UENUM(BlueprintType)
enum class ECompositePassResampleMode : uint8
{
	/** Fixed target resolution in pixels. */
	Resolution,

	/** Target resolution relative to the output resolution. */
	Scale,
};

/**
 * Degrades the layer by resampling it to a lower resolution and back up to full size.
 * Use this to match CG detail to a lower-resolution plate.
 */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew, CollapseCategories, meta = (DisplayName = "Resample"))
class UCompositePassResample : public UCompositePassBase
{
	GENERATED_BODY()

public:
	UE_API UCompositePassResample(const FObjectInitializer& ObjectInitializer);

	UE_API ~UCompositePassResample();

	UE_API virtual bool GetIsActive() const override;

	UE_API virtual FCompositeCorePassProxy* GetProxy(
		const UE::CompositeCore::FPassInputDecl& InputDecl,
		FCompositeTraversalContext& InContext,
		FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

	/** Smallest intermediate resolution the pass will resample to, per axis. */
	static constexpr int32 MinTargetResolution = 1;

	/**
	 * Hard target-area budget, including Blueprint and Sequencer inputs (128 MiB in RGBA16F).
	 *
	 * Bounds the target only. An extreme reduction stages through intermediates sized from the input,
	 * so peak transient memory follows the input resolution rather than this.
	 */
	static constexpr int64 MaxTargetPixels = 4096LL * 4096LL;

	/** Runtime bounds for Scale mode, applied to Blueprint and Sequencer values as well. */
	static constexpr float MinScalePercent = 1.0f;
	static constexpr float MaxScalePercent = 400.0f;

public:
	/** Specify the target resolution in pixels or as a percentage of the output resolution. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	ECompositePassResampleMode Mode;

	/**
	 * Target resolution in pixels. Lower values reduce detail.
	 * Use Scale mode to follow changes in output resolution.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (EditCondition = "Mode == ECompositePassResampleMode::Resolution", EditConditionHides, ClampMin = "1"))
	FIntPoint TargetResolution;

	/**
	 * Target resolution as a percentage of the output resolution. Lower values reduce detail.
	 * Values above 100% only affect inputs larger than the output.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (EditCondition = "Mode == ECompositePassResampleMode::Scale", EditConditionHides, DisplayName = "Scale", ClampMin = "1.0", ClampMax = "400.0", UIMin = "1.0", UIMax = "100.0", Units = "Percent"))
	float ScalePercent;

	/** Filter used to resample the image to the target resolution. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	ECompositeResamplingFilter DownsampleFilter;

	/** Filter used to resample the image from the target resolution to the output resolution. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	ECompositeResamplingFilter UpsampleFilter;

	/**
	 * Calculate the target height from the target width using the output aspect ratio.
	 * Overrides the specified target height.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay, meta = (EditCondition = "Mode == ECompositePassResampleMode::Resolution", EditConditionHides))
	bool bMatchAspectRatio;

	/**
	 * Filter gamma or sRGB input in linear space, then restore its original encoding.
	 * Has no effect on input already in linear space.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay)
	bool bFilterInLinearSpace = true;
};

namespace UE
{
	namespace Composite
	{
		namespace Private
		{
			using namespace CompositeCore;

			/**
			 * Render-thread proxy for the resample pass.
			 *
			 * Resamples down to the target resolution and back up to the output resolution, one axis
			 * per RDG pass. Everything runs inside a single graph on the current frame's input, so the
			 * pass adds no latency -- important when the layer carries tracked CG that must stay locked
			 * to the plate.
			 */
			class FCompositePassResampleProxy : public FCompositeCorePassProxy
			{
			public:
				IMPLEMENT_COMPOSITE_PASS(FCompositePassResampleProxy);

				using FCompositeCorePassProxy::FCompositeCorePassProxy;

				/** Adds the down- and up-resample RDG passes and returns the degraded image at output resolution. */
				virtual FPassTexture Add(
					FRDGBuilder& GraphBuilder,
					const FSceneView& InView,
					const FPassInputArray& Inputs,
					const FPassContext& PassContext) const override;

				/**
				 * Resolves the target with allocation bounds. A matching input size permits an
				 * identity above the budget, since Add then passes through without an intermediate.
				 */
				FIntPoint ResolveTargetSize(const FIntPoint& OutputSize, const FIntPoint& InputSize = FIntPoint::ZeroValue) const;

				/** Next single-axis extent, bounded to the shader's reduction support. */
				static int32 GetNextAxisSize(int32 InputExtent, int32 TargetExtent, ECompositeResamplingFilter Filter);

				/** Whether the intermediate resolution is an explicit pixel size or a percentage of the output. */
				ECompositePassResampleMode Mode = ECompositePassResampleMode::Resolution;

				/** Explicit intermediate resolution, used in Resolution mode. */
				FIntPoint TargetResolution = FIntPoint(1920, 1080);

				/** Intermediate resolution as a percentage of the output, used in Scale mode. */
				float ScalePercent = 33.0f;

				/** Filter used for the reduction to the target resolution. */
				ECompositeResamplingFilter DownsampleFilter = ECompositeResamplingFilter::Bilinear;

				/** Filter used for the scale back up to the output resolution. */
				ECompositeResamplingFilter UpsampleFilter = ECompositeResamplingFilter::Bilinear;

				/** Derive the target height from the target width using the output aspect ratio. */
				bool bMatchAspectRatio = false;

				/** When true, the chain decodes to linear on its first step and re-encodes on its last. */
				bool bFilterInLinearSpace = true;
			};
		}
	}
}

#undef UE_API

