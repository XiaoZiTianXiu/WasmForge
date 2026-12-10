// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassSharpen.h"

#include "CoreTypes.h"
#include "GlobalShader.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "PixelFormat.h"
#include "PixelShaderUtils.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RHI.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "SceneRenderingAllocator.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "ShaderPermutation.h"
#include "Templates/UnrealTemplate.h"
#include "UnrealClient.h"

DECLARE_GPU_STAT_NAMED(FCompositeSharpen, TEXT("Composite.Sharpen"));

class FCompositePassSharpenShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositePassSharpenShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositePassSharpenShader, FGlobalShader);

	class FMethodDim : SHADER_PERMUTATION_INT("SHARPEN_METHOD", static_cast<int32>(ECompositePassSharpenMethod::Count));
	class FSharpenAlphaDim : SHADER_PERMUTATION_BOOL("SHARPEN_ALPHA");
	using FPermutationDomain = TShaderPermutationDomain<FMethodDim, FSharpenAlphaDim>;

	// Keep the enum ordering and count synchronized with SHARPEN_METHOD in the shader.
	static_assert(static_cast<int32>(ECompositePassSharpenMethod::UnsharpMask) == 0, "Shader SHARPEN_METHOD contract: UnsharpMask must be 0");
	static_assert(static_cast<int32>(ECompositePassSharpenMethod::Edges) == 1, "Shader SHARPEN_METHOD contract: Edges must be 1");
	static_assert(static_cast<int32>(ECompositePassSharpenMethod::Count) == 2, "Update CompositeSharpen.usf when adding a sharpening method");

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER(FScreenTransform, SvPositionToInputTextureUV)
		SHADER_PARAMETER(float, Amount)
		SHADER_PARAMETER(float, Threshold)
		SHADER_PARAMETER(float, EdgeThreshold)
		SHADER_PARAMETER(int32, Radius)
		SHADER_PARAMETER(uint32, bInvertedAlpha)
		SHADER_PARAMETER(uint32, SourceEncoding)
		SHADER_PARAMETER(uint32, ReconstructionMask)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCompositePassSharpenShader, "/Plugin/Composite/Private/CompositeSharpen.usf", "MainPS", SF_Pixel);

namespace UE::Composite::Private
{
	using namespace CompositeCore;

	FPassTexture FCompositePassSharpenProxy::Add(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const FPassInputArray& Inputs,
		const FPassContext& PassContext) const
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeSharpen, "Composite.Sharpen");

		check(ValidateInputs(Inputs));

		const UE::CompositeCore::FResourceMetadata& Metadata = Inputs[0].Metadata;
		const FScreenPassTexture& InputTexture = Inputs[0].Texture;

		FScreenPassRenderTarget Output = Inputs.OverrideOutput;

		if (!Output.IsValid())
		{
			// Do not narrow an FP32 input (including HDR values outside the FP16 range) to scene color.
			const EPixelFormat InputFormat = InputTexture.Texture->Desc.Format;
			const EPixelFormat OutputFormat = InputFormat == PF_A32B32G32R32F ? InputFormat : PF_Unknown;

			Output = CreateOutputRenderTarget(GraphBuilder, InView, PassContext.OutputViewRect, InputTexture.Texture->Desc, TEXT("CompositeSharpenOutput"), OutputFormat);
		}

		FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());

		FCompositePassSharpenShader::FPermutationDomain PermutationVector;
		const int32 MethodIndex = static_cast<int32>(Method);
		PermutationVector.Set<FCompositePassSharpenShader::FMethodDim>(
			MethodIndex < static_cast<int32>(ECompositePassSharpenMethod::Count)
			? MethodIndex : static_cast<int32>(ECompositePassSharpenMethod::UnsharpMask));
		PermutationVector.Set<FCompositePassSharpenShader::FSharpenAlphaDim>(bSharpenAlpha);

		FCompositePassSharpenShader::FParameters* Parameters = GraphBuilder.AllocParameters<FCompositePassSharpenShader::FParameters>();

		const bool bResize = InputTexture.ViewRect.Size() != Output.ViewRect.Size();
		const bool bReconstructInput = bResize && Metadata.Encoding != EEncoding::Linear;
		// Keep native-resolution kernel taps exact; decode encoded resize taps before interpolation.
		FRHISamplerState* Sampler = bResize && !bReconstructInput
			? TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI()
			: TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		Parameters->Input = GetScreenPassTextureInput(InputTexture, Sampler);
		Parameters->ReconstructionMask = GetInputReconstructionMask(InputTexture.ViewRect.Size(), Output.ViewRect.Size(), Metadata.Encoding);

		const float Gamma = InView.Family->RenderTarget->GetDisplayGamma();
		Parameters->DisplayGamma = FVector2f(Gamma, 1.0f / Gamma);

		Parameters->SvPositionToInputTextureUV = (
			FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Output), FScreenTransform::ETextureBasis::TexelPosition, FScreenTransform::ETextureBasis::ViewportUV) *
			FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(InputTexture), FScreenTransform::ETextureBasis::ViewportUV, FScreenTransform::ETextureBasis::TextureUV));
		Parameters->Amount = FMath::IsFinite(Amount) ? FMath::Clamp(Amount, 0.0f, UCompositePassSharpen::MaxAmount) : 0.0f;
		Parameters->Threshold = FMath::IsFinite(Threshold) ? FMath::Clamp(Threshold, 0.0f, 1.0f) : 0.0f;
		Parameters->EdgeThreshold = FMath::IsFinite(EdgeThreshold) ? FMath::Clamp(EdgeThreshold, 0.0f, 1.0f) : 0.0f;
		Parameters->Radius = FMath::Clamp(Radius, 1, UCompositePassSharpen::MaxRadius);
		Parameters->bInvertedAlpha = static_cast<uint32>(Metadata.bInvertedAlpha);
		Parameters->SourceEncoding = static_cast<uint32>(Metadata.Encoding);
		Parameters->RenderTargets[0] = Output.GetRenderTargetBinding();

		TShaderMapRef<FCompositePassSharpenShader> PixelShader(GlobalShaderMap, PermutationVector);
		FPixelShaderUtils::AddFullscreenPass(
			GraphBuilder,
			GlobalShaderMap,
			RDG_EVENT_NAME("Composite.Sharpen (%dx%d)", Output.ViewRect.Width(), Output.ViewRect.Height()),
			PixelShader,
			Parameters,
			Output.ViewRect
		);

		return UE::CompositeCore::FPassTexture{ MoveTemp(Output), Metadata };
	}
}

UCompositePassSharpen::UCompositePassSharpen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, Method(ECompositePassSharpenMethod::UnsharpMask)
	, Amount(0.5f)
	, Radius(1)
	, Threshold(0.0f)
	, EdgeThreshold(0.05f)
	, bSharpenAlpha(true)
{
}

UCompositePassSharpen::~UCompositePassSharpen() = default;

bool UCompositePassSharpen::GetIsActive() const
{
	// Avoid a full-resolution draw at neutral strength.
	return Super::GetIsActive() && FMath::IsFinite(Amount) && (Amount > MinAmount);
}

FCompositeCorePassProxy* UCompositePassSharpen::GetProxy(
	const UE::CompositeCore::FPassInputDecl& InputDecl,
	FCompositeTraversalContext& InContext,
	FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	using namespace UE::Composite::Private;

	FCompositePassSharpenProxy* Proxy = InFrameAllocator.Create<FCompositePassSharpenProxy>(UE::CompositeCore::FPassInputDeclArray{ InputDecl });
	Proxy->Method = Method;
	Proxy->Amount = Amount;
	Proxy->Radius = Radius;
	Proxy->Threshold = Threshold;
	Proxy->EdgeThreshold = EdgeThreshold;
	Proxy->bSharpenAlpha = bSharpenAlpha;

	return Proxy;
}
