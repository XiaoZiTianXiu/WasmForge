// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBase.h"
#include "CoreTypes.h"
#include "Passes/CompositeCorePassProxy.h"
#include "UObject/ObjectMacros.h"

#include "CompositePassSharpen.generated.h"

#define UE_API COMPOSITE_API

/** Sharpening method. */
UENUM(BlueprintType)
enum class ECompositePassSharpenMethod : uint8
{
	/**
	 * Classic unsharp mask: subtract a Gaussian-blurred copy and add the difference back. The
	 * familiar comp control set (Radius, Amount, Threshold) and the most predictable, which is what
	 * makes it the default -- it is the operation a compositor already expects, and Radius gives it a
	 * scale control Edges does not have. It haloes on high-contrast edges; lower Amount or raise
	 * Threshold to back that off.
	 *
	 * Filters premultiplied color in linear light. Amount is a multiplier.
	 */
	UnsharpMask,

	/**
	 * Sharpens only where there is an edge, scaling strength by the local gradient, so structure gets
	 * crisper while flat areas are left alone and plate grain and sensor noise are not amplified.
	 * A fixed 3x3 cross: much cheaper than Unsharp Mask, but with no scale control.
	 *
	 * EdgeThreshold sets the gradient at which it reaches full strength, and zero reaches it
	 * everywhere -- which is the raw kernel with nothing gating it.
	 */
	Edges,

	/** Keep last: used by the shader permutation dimension and its compile-time contract. */
	Count UMETA(Hidden),
};

/**
 * Sharpens the layer input.
 *
 * Sharpening darkens one side of a high-contrast edge as it brightens the other. Every method here
 * runs in linear light with the input's alpha convention normalized, which is what keeps that
 * darkening proportionate instead of the dark rim left by filtering encoded values.
 */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew, CollapseCategories, meta = (DisplayName = "Sharpen"))
class UCompositePassSharpen : public UCompositePassBase
{
	GENERATED_BODY()

public:
	UE_API UCompositePassSharpen(const FObjectInitializer& ObjectInitializer);

	UE_API ~UCompositePassSharpen();

	UE_API virtual bool GetIsActive() const override;

	UE_API virtual FCompositeCorePassProxy* GetProxy(
		const UE::CompositeCore::FPassInputDecl& InputDecl,
		FCompositeTraversalContext& InContext,
		FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

	/** Smallest Amount that still does anything; below this the pass reports inactive and is skipped. */
	static constexpr float MinAmount = 1e-3f;

	/** Runtime Amount limit, including Blueprint and Sequencer; the UI slider stops at 10. */
	static constexpr float MaxAmount = 100.0f;

	/** Largest Unsharp Mask radius; cost is quadratic in this, so the top of the range is expensive. */
	static constexpr int32 MaxRadius = 10;

public:
	/** Sharpening method. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	ECompositePassSharpenMethod Method;

	/**
	 * Sharpening strength. 0 disables the pass entirely; 1 is full strength for the chosen method.
	 *
	 * Values above about 2 are available but blunt: overshoot grows linearly and edge undershoot is
	 * clipped at black, so they ring rather than resolve. If the result is too soft, raise Radius --
	 * at Radius 1 the blur is sigma 0.5 and the high-pass only sees a third of the local difference,
	 * which no amount of gain recovers cleanly.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "0.0", ClampMax = "100.0", UIMin = "0.0", UIMax = "10.0"))
	float Amount = 0.5f;

	/**
	 * Radius of the blur that Unsharp Mask subtracts, in pixels. Larger radii sharpen coarser detail:
	 * small values crisp up texture and edges, large values read as local contrast or bloom recovery.
	 *
	 * Cost is the square of this, because the kernel is 2D and not separated -- 9 taps per pixel at 1,
	 * 441 at 10. The loop is dynamic, so a low radius pays nothing for the high ceiling, but the top
	 * of the range is genuinely expensive at high output resolutions.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "1", ClampMax = "10", UIMin = "1", UIMax = "10", EditCondition = "Method == ECompositePassSharpenMethod::UnsharpMask", EditConditionHides))
	int32 Radius = 1;

	/**
	 * Detail below this contrast is left alone, so plate grain and sensor noise are not amplified.
	 * In linear light, so a small value goes a long way in the shadows.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "0.1", EditCondition = "Method == ECompositePassSharpenMethod::UnsharpMask", EditConditionHides))
	float Threshold = 0.0f;

	/**
	 * Luminance gradient at which Edges reaches full strength. Anything flatter is sharpened
	 * proportionally less, and a perfectly flat region not at all. Lower values sharpen more of the
	 * image; raise it to confine the effect to strong structure and leave grain alone. In linear
	 * light, so a small value goes a long way in the shadows. Zero sharpens everywhere, leaving the
	 * kernel ungated.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "0.25", EditCondition = "Method == ECompositePassSharpenMethod::Edges", EditConditionHides))
	float EdgeThreshold = 0.05f;

	/**
	 * Sharpen alpha as well as color. Clamping opacity rescales premultiplied RGB to preserve
	 * foreground color, including HDR values.
	 *
	 * On by default, because the input is premultiplied and a linear filter only keeps premultiplied
	 * data self-consistent if the same kernel reaches both RGB and alpha. Sharpening color alone lets
	 * RGB exceed alpha at soft matte edges, and the result of compositing that over a plate then
	 * depends on the plate: an edge texel driven to RGB 0.90 while alpha stays 0.80 reads 1.10 over
	 * white and 0.90 over black. Turning this off is only correct for straight (unassociated) alpha,
	 * which this pass has no way to detect.
	 *
	 * The trade-off it buys is real, though: sharpening a matte hardens its edge and gives back some of
	 * the aliasing the antialiasing existed to remove. Turn it off if that matters more than the
	 * premultiplied invariant, and expect a background-dependent fringe.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", AdvancedDisplay)
	bool bSharpenAlpha = true;
};

namespace UE
{
	namespace Composite
	{
		namespace Private
		{
			using namespace CompositeCore;

			/** Render-thread proxy for the sharpen pass. One draw, one 2D neighborhood, no intermediate. */
			class FCompositePassSharpenProxy : public FCompositeCorePassProxy
			{
			public:
				IMPLEMENT_COMPOSITE_PASS(FCompositePassSharpenProxy);

				using FCompositeCorePassProxy::FCompositeCorePassProxy;

				/** Adds the sharpen RDG pass and returns the sharpened output. */
				virtual FPassTexture Add(
					FRDGBuilder& GraphBuilder,
					const FSceneView& InView,
					const FPassInputArray& Inputs,
					const FPassContext& PassContext) const override;

				/** Sharpening method, selecting the shader permutation. */
				ECompositePassSharpenMethod Method = ECompositePassSharpenMethod::UnsharpMask;
				/** Sharpening strength. */
				float Amount = 0.5f;
				/** Unsharp Mask blur radius in pixels. */
				int32 Radius = 1;
				/** Unsharp Mask contrast threshold, in linear light. */
				float Threshold = 0.0f;
				/** Luminance gradient at which Edges reaches full strength, in linear light. */
				float EdgeThreshold = 0.05f;
				/** When true, alpha is sharpened alongside color. */
				bool bSharpenAlpha = true;
			};
		}
	}
}

#undef UE_API
