// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBase.h"
#include "CoreTypes.h"
#include "Math/IntPoint.h"
#include "Passes/CompositeCorePassProxy.h"
#include "UObject/ObjectMacros.h"

#include "CompositePassBlur.generated.h"

#define UE_API COMPOSITE_API

/** Blur method type. */
UENUM(BlueprintType)
enum class ECompositePassBlurMethod : uint8
{
	Gaussian,
};

/**
 * Applies a blur to the layer input.
 * Currently supports Gaussian blur with independent X and Y radius controls.
 */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew, CollapseCategories, meta = (DisplayName = "Blur"))
class UCompositePassBlur : public UCompositePassBase
{
	GENERATED_BODY()

public:
	UE_API UCompositePassBlur(const FObjectInitializer& ObjectInitializer);

	UE_API ~UCompositePassBlur();

	UE_API virtual bool GetIsActive() const override;

	UE_API virtual FCompositeCorePassProxy* GetProxy(
		const UE::CompositeCore::FPassInputDecl& InputDecl,
		FCompositeTraversalContext& InContext,
		FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

	UE_API virtual void PostLoad() override;

	/** Runtime bound as well as a details-panel limit. */
	static constexpr int32 MaxRadius = 64;

public:
	/** Blur pass method. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite")
	ECompositePassBlurMethod Method;

	/** Blur radius in source pixels (X = horizontal, Y = vertical). Zero disables blurring on that axis. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", meta = (DisplayName = "Radius", ClampMin = "0", ClampMax = "64", UIMin = "0", UIMax = "64", AllowPreserveRatio))
	FIntPoint RadiusXY = FIntPoint(1, 1);

	/** Only blur the alpha channel, leaving RGB unchanged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite", AdvancedDisplay)
	bool bAlphaOnly = false;

	/**
	 * Decode input marked as gamma or sRGB to linear light before blurring, then re-encode the result.
	 * On by default.
	 *
	 * No effect on input already in linear space, such as scene renders or plates already decoded by
	 * Unreal. Disabling this does not convert linear input to gamma space.
	 *
	 * No effect under Alpha Only.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay, meta = (EditCondition = "!bAlphaOnly"))
	bool bFilterInLinearSpace = true;

#if WITH_EDITORONLY_DATA
private:
	/** Deprecated scalar radius from prior versions. Tagged-property load matches old "Radius" int32 tag; migrated to RadiusXY in PostLoad. */
	UE_DEPRECATED(5.8, "Radius has been deprecated, use RadiusXY instead.")
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Radius has been deprecated, use RadiusXY instead."))
	int32 Radius_DEPRECATED = 0;
#endif
};

namespace UE
{
	namespace Composite
	{
		namespace Private
		{
			using namespace CompositeCore;

			/** Render-thread proxy for the Gaussian blur pass. Runs a separable horizontal + vertical convolution over the input. */
			class FCompositePassBlurProxy : public FCompositeCorePassProxy
			{
			public:
				IMPLEMENT_COMPOSITE_PASS(FCompositePassBlurProxy);

				using FCompositeCorePassProxy::FCompositeCorePassProxy;

				/**
				 * Filters in linear light, preserving source-pixel radii while resizing.
				 * Intermediate storage is FP16 unless the input is PF_A32B32G32R32F.
				 * Decoded values must fit that range; an output override does not widen intermediates.
				 */
				virtual FPassTexture Add(
					FRDGBuilder& GraphBuilder,
					const FSceneView& InView,
					const FPassInputArray& Inputs,
					const FPassContext& PassContext) const override;

				/** Blur kernel half-width in pixels (X = horizontal, Y = vertical). */
				FIntPoint Radius = FIntPoint(1, 1);

				/** When true, only the alpha channel is blurred; RGB is passed through unchanged. */
				bool bAlphaOnly = false;

				/** When true, decode RGB before filtering and re-encode the output. */
				bool bFilterInLinearSpace = true;
			};
		}
	}
}

#undef UE_API

