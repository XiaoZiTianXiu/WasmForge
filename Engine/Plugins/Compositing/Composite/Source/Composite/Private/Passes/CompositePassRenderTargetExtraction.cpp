// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassRenderTargetExtraction.h"

#include "Async/TaskGraphInterfaces.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Passes/CompositeCorePassProxy.h"
#include "PixelShaderUtils.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "TextureResource.h"

DECLARE_GPU_STAT_NAMED(FCompositeRenderTargetExtraction, TEXT("Composite.RenderTargetExtraction"));

class FCompositeRenderTargetExtractionShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositeRenderTargetExtractionShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositeRenderTargetExtractionShader, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER(FScreenTransform, SvPositionToInputTextureUV)
		SHADER_PARAMETER(uint32, bInvertAlpha)
		SHADER_PARAMETER(uint32, SourceEncoding)
		SHADER_PARAMETER(uint32, ReconstructionMask)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCompositeRenderTargetExtractionShader, "/Plugin/Composite/Private/CompositeRenderTargetExtraction.usf", "MainPS", SF_Pixel);

namespace UE::Composite::Private
{
	FScreenPassTexture AddRenderTargetExtractionPass(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const FScreenPassTexture& Input,
		ESamplerFilter InputFilter,
		bool bInvertAlpha,
		uint32 SourceEncoding,
		FVector2f DisplayGamma,
		const FScreenPassRenderTarget& Output)
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeRenderTargetExtraction, "Composite.RenderTargetExtraction");

		FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());

		FCompositeRenderTargetExtractionShader::FParameters* Parameters = GraphBuilder.AllocParameters<FCompositeRenderTargetExtractionShader::FParameters>();
		Parameters->ReconstructionMask = InputFilter == SF_Point
			? 0u
			: UE::CompositeCore::GetInputReconstructionMask(
				Input.ViewRect.Size(), Output.ViewRect.Size(), static_cast<UE::CompositeCore::EEncoding>(SourceEncoding));

		FRHISamplerState* Sampler = InputFilter == SF_Point || Parameters->ReconstructionMask != 0
			? TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI()
			: TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();

		Parameters->Input = GetScreenPassTextureInput(Input, Sampler);
		Parameters->SvPositionToInputTextureUV =
			FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Output), FScreenTransform::ETextureBasis::TexelPosition, FScreenTransform::ETextureBasis::ViewportUV) *
			FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Input), FScreenTransform::ETextureBasis::ViewportUV, FScreenTransform::ETextureBasis::TextureUV);
		Parameters->bInvertAlpha = bInvertAlpha ? 1u : 0u;
		Parameters->SourceEncoding = SourceEncoding;
		Parameters->DisplayGamma = DisplayGamma;
		Parameters->RenderTargets[0] = Output.GetRenderTargetBinding();

		TShaderMapRef<FCompositeRenderTargetExtractionShader> PixelShader(GlobalShaderMap);
		FPixelShaderUtils::AddFullscreenPass(
			GraphBuilder,
			GlobalShaderMap,
			RDG_EVENT_NAME("Composite.RenderTargetExtraction (%dx%d)", Output.ViewRect.Width(), Output.ViewRect.Height()),
			PixelShader,
			Parameters,
			Output.ViewRect);

		return Output;
	}

	FPassTexture FRenderTargetExtractionPassProxy::Add(FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPassInputArray& Inputs, const FPassContext& PassContext) const
	{
		check(ValidateInputs(Inputs));

		const FResourceMetadata& Metadata = Inputs[0].Metadata;
		const FScreenPassTexture& Input = Inputs[0].Texture;

		// --- Side extraction into the user render target ---
		if (TargetResource != nullptr && (bIsPreprocessing || !InView.bIsSceneCapture))
		{
			FRHITexture* TargetRHI = TargetResource->GetRenderTargetTexture();
			if (TargetRHI == nullptr)
			{
				// Some render target resources only expose the shader-resource texture; fall back to it.
				TargetRHI = TargetResource->GetTextureRHI();
			}

			if (TargetRHI != nullptr)
			{
				const FIntPoint TargetExtent = TargetResource->GetSizeXY();

				TRefCountPtr<IPooledRenderTarget> PooledRT = CreateRenderTarget(TargetRHI, TEXT("CompositeRenderTargetExtraction"));
				FRDGTextureRef TargetTexture = GraphBuilder.RegisterExternalTexture(PooledRT);

				const FIntRect TargetRect(FIntPoint::ZeroValue, TargetExtent);
				FScreenPassRenderTarget ExtractOutput(FScreenPassTexture(TargetTexture, TargetRect), ERenderTargetLoadAction::ENoAction);

				// Decode to linear using the source encoding (matches the merge pass). When the user opts to
				// preserve the source encoding, force None so the sampled values are written verbatim.
				const uint32 SourceEncoding = bConvertToLinear ? static_cast<uint32>(Metadata.Encoding) : 0u;

				float Gamma = 2.2f;
				if (InView.Family != nullptr && InView.Family->RenderTarget != nullptr)
				{
					Gamma = InView.Family->RenderTarget->GetDisplayGamma();
				}
				const FVector2f DisplayGamma(Gamma, (Gamma > 0.0f) ? (1.0f / Gamma) : 0.0f);

				AddRenderTargetExtractionPass(
					GraphBuilder, InView, Input, Metadata.Filter, Metadata.bInvertedAlpha,
					SourceEncoding, DisplayGamma, ExtractOutput);

				// Optional: converge the asset's resolution to the source on a later game-thread tick.
				if (bMatchSourceResolution)
				{
					const FIntPoint SourceExtent = Input.ViewRect.Size();
					if (SourceExtent.X > 0 && SourceExtent.Y > 0 && SourceExtent != TargetExtent)
					{
						TWeakObjectPtr<UTextureRenderTarget2D> WeakRT = WeakRenderTarget;
						AsyncTask(ENamedThreads::GameThread, [WeakRT, SourceExtent]()
						{
							if (UTextureRenderTarget2D* RT = WeakRT.Get())
							{
								RT->ResizeTarget(SourceExtent.X, SourceExtent.Y);
							}
						});
					}
				}
			}
		}

		// --- Pipeline pass-through: stays transparent to alpha ---
		if (Inputs.OverrideOutput.IsValid())
		{
			// Last pass in the chain owns the bound output; forward the input into it unchanged.
			AddDrawTexturePass(GraphBuilder, InView, Input, Inputs.OverrideOutput);
			return FPassTexture{ Inputs.OverrideOutput, Metadata };
		}

		// Mid-stack: return the input untouched (zero-cost true pass-through).
		return Inputs[0];
	}
}

UCompositePassRenderTargetExtraction::UCompositePassRenderTargetExtraction(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UCompositePassRenderTargetExtraction::~UCompositePassRenderTargetExtraction() = default;

bool UCompositePassRenderTargetExtraction::GetIsActive() const
{
	return GetIsEnabled() && IsValid(RenderTarget);
}

FCompositeCorePassProxy* UCompositePassRenderTargetExtraction::GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;

	if (!IsValid(RenderTarget))
	{
		return nullptr;
	}

	// Resolve the render-thread resource on the game thread; captured raw for this frame only.
	FTextureRenderTargetResource* Resource = RenderTarget->GameThread_GetRenderTargetResource();
	if (Resource == nullptr)
	{
		return nullptr;
	}

	FRenderTargetExtractionPassProxy* Proxy = InFrameAllocator.Create<FRenderTargetExtractionPassProxy>(FPassInputDeclArray{ InputDecl });
	Proxy->TargetResource = Resource;
	Proxy->WeakRenderTarget = RenderTarget;
	Proxy->bMatchSourceResolution = bMatchSourceResolution;
	Proxy->bConvertToLinear = bConvertToLinear;
	Proxy->bIsPreprocessing = InContext.bIsPreprocessing;
	// Preprocessing finishes before either location. Post-processing writes can invalidate another layer's
	// cached inputs, or be overwritten by another extraction, so the whole stack must run at each location.
	InContext.bHasPostProcessingExternalWrites |= !InContext.bIsPreprocessing;
	return Proxy;
}
