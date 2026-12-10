// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBase.h"
#include "RHIDefinitions.h"

#include "CompositePassRenderTargetExtraction.generated.h"

#define UE_API COMPOSITE_API

class FRDGBuilder;
class FSceneView;
class FTextureRenderTargetResource;
class UTextureRenderTarget2D;
struct FScreenPassTexture;
struct FScreenPassRenderTarget;

namespace UE::Composite::Private
{
	/**
	 * Draws Input into Output (a render-target-bound texture), rescaling the source to the
	 * output viewport and normalizing alpha. When bInvertAlpha is true the output alpha is
	 * 1 - Input alpha (un-inverting the scene-color convention). RGB is decoded to linear
	 * according to SourceEncoding (0 = none/linear, 1 = gamma, 2 = sRGB; matches EEncoding
	 * and CompositeCoreMerge.usf); pass 0 to copy RGB unchanged. DisplayGamma is (gamma,
	 * 1/gamma), used for the gamma-decode path. InputFilter selects point or bilinear reconstruction.
	 * Returns Output.
	 */
	UE_API FScreenPassTexture AddRenderTargetExtractionPass(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const FScreenPassTexture& Input,
		ESamplerFilter InputFilter,
		bool bInvertAlpha,
		uint32 SourceEncoding,
		FVector2f DisplayGamma,
		const FScreenPassRenderTarget& Output);
}

/**
 * Transparent pass-through that side-copies the buffer state at this point in the pass stack
 * into a user-specified render target. Insertable anywhere.
 *
 * Use sparingly: the compositing pipeline normally keeps intermediate results in transient
 * render-graph (RDG) textures, which alias memory and are more efficient. This pass instead
 * writes into a persistent render target asset, so each one adds memory and rendering cost.
 */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew, CollapseCategories, meta = (DisplayName = "Render Target Extraction"))
class UCompositePassRenderTargetExtraction : public UCompositePassBase
{
	GENERATED_BODY()

public:
	/** Constructor */
	UE_API UCompositePassRenderTargetExtraction(const FObjectInitializer& ObjectInitializer);

	/** Destructor */
	UE_API ~UCompositePassRenderTargetExtraction();

	UE_API virtual FCompositeCorePassProxy* GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

	UE_API virtual bool GetIsActive() const override;

public:
	/** Destination render target that receives the buffer state at this point in the pass stack. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite")
	TObjectPtr<UTextureRenderTarget2D> RenderTarget;

	/** When enabled, resizes the render target asset to match the source resolution (converges over one frame). Otherwise the source is rescaled into the authored size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite")
	bool bMatchSourceResolution = false;

	/** Advanced: decode the extracted color to linear using the source's color encoding. Disable to write the source's encoded values verbatim (e.g. to keep an sRGB render target sRGB-encoded). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Composite")
	bool bConvertToLinear = true;
};

namespace UE::Composite::Private
{
	using namespace CompositeCore;

	/** Render-thread proxy: extracts the input into the captured render target, then forwards the input unchanged. */
	class FRenderTargetExtractionPassProxy : public FCompositeCorePassProxy
	{
	public:
		IMPLEMENT_COMPOSITE_PASS(FRenderTargetExtractionPassProxy);

		using FCompositeCorePassProxy::FCompositeCorePassProxy;

		/** Side-copies Input[0] into TargetResource, then returns Input[0] (or the bound override) unchanged. */
		FPassTexture Add(FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPassInputArray& Inputs, const FPassContext& PassContext) const override;

		/** Captured render-thread render target resource (valid for the frame). */
		FTextureRenderTargetResource* TargetResource = nullptr;

		/** Weak handle used only for the optional game-thread resize. */
		TWeakObjectPtr<UTextureRenderTarget2D> WeakRenderTarget;

		/** Mirror of UCompositePassRenderTargetExtraction::bMatchSourceResolution. */
		bool bMatchSourceResolution = false;

		/** Mirror of UCompositePassRenderTargetExtraction::bConvertToLinear. */
		bool bConvertToLinear = true;

		/**
		 * True when this pass was collected as a preprocessing pass (e.g. within a plate layer's media
		 * passes) rather than a post-processing pass. Preprocessing runs once per frame on whichever view
		 * renders first, which may be a scene-capture view when a scene capture (e.g. ShadowReflection) is active.
		 * The scene-capture skip below is only meaningful for post-processing passes, so it is bypassed when preprocessing.
		 */
		bool bIsPreprocessing = false;
	};
}

#undef UE_API
