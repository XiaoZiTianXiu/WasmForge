// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassBlur.h"

#include "GlobalShader.h"
#include "Math/IntRect.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "Misc/AssertionMacros.h"
#include "PixelShaderUtils.h"
#include "PixelFormat.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "SceneRenderingAllocator.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderCore.h"
#include "ShaderParameterStruct.h"
#include "ShaderPermutation.h"
#include "Templates/UnrealTemplate.h"
#include "UnrealClient.h"

DECLARE_GPU_STAT_NAMED(FCompositeBlur, TEXT("Composite.Blur"));

class FCompositePassBlurShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositePassBlurShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositePassBlurShader, FGlobalShader);

	class FAlphaOnlyDim : SHADER_PERMUTATION_BOOL("ALPHA_ONLY");
	class FReconstructionDim : SHADER_PERMUTATION_INT("RECONSTRUCTION_MASK", 4);
	class FReadEncodingDim : SHADER_PERMUTATION_INT("READ_ENCODING", 3);
	using FPermutationDomain = TShaderPermutationDomain<FAlphaOnlyDim, FReconstructionDim, FReadEncodingDim>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER(FScreenTransform, SvPositionToInputTextureUV)
		SHADER_PARAMETER(uint32, SampleCount)
		SHADER_PARAMETER(float, CenterWeight)
		SHADER_PARAMETER_ARRAY(FVector4f, Samples, [UCompositePassBlur::MaxRadius])
		SHADER_PARAMETER(uint32, WriteEncoding)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		SHADER_PARAMETER(uint32, bClampToHalf)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain Permutation(Parameters.PermutationId);
		const bool bLinear = Permutation.Get<FReadEncodingDim>() == static_cast<int32>(UE::CompositeCore::EEncoding::Linear);

		return (!bLinear || Permutation.Get<FReconstructionDim>() == 0)
			&& (!Permutation.Get<FAlphaOnlyDim>() || bLinear);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("MAX_BLUR_RADIUS"), UCompositePassBlur::MaxRadius);
	}
};
IMPLEMENT_GLOBAL_SHADER(FCompositePassBlurShader, "/Plugin/Composite/Private/CompositeBlur.usf", "MainPS", SF_Pixel);

namespace UE::Composite::Private
{
	using namespace CompositeCore;

	namespace
	{
		enum class EGaussianBlurSamplingMode : uint8
		{
			Separate,
			Paired,
			PairedHalfTexel,
			Count
		};

		struct FGaussianBlurSample
		{
			float Offset;
			float Weight;
		};

		struct FGaussianBlurKernel
		{
			float CenterWeight = 1.0f;
			uint32 SampleCount = 0;
			FGaussianBlurSample Samples[UCompositePassBlur::MaxRadius] = {};
		};

		FGaussianBlurKernel MakeGaussianBlurKernel(int32 Radius, EGaussianBlurSamplingMode SamplingMode)
		{
			const bool bUsePairedTaps = SamplingMode != EGaussianBlurSamplingMode::Separate;
			const bool bHalfTexelPhase = SamplingMode == EGaussianBlurSamplingMode::PairedHalfTexel;

			float Weights[UCompositePassBlur::MaxRadius + 2];
			Weights[0] = 1.0f;
			float TotalWeight = 1.0f;

			for (int32 Index = 1; Index <= Radius; ++Index)
			{
				const float Distance = PI * static_cast<float>(Index) / Radius;
				Weights[Index] = FMath::Exp(-0.5f * Distance * Distance);
				TotalWeight += 2.0f * Weights[Index];
			}

			if (bHalfTexelPhase)
			{
				// Even integer downscales land halfway between texels. Fold that interpolation
				// into the kernel before pairing; pairing the original weights changes the filter.
				Weights[Radius + 1] = 0.0f;

				for (int32 Index = 0; Index <= Radius; ++Index)
				{
					Weights[Index] = 0.5f * (Weights[Index] + Weights[Index + 1]);
				}
			}

			FGaussianBlurKernel Kernel;
			Kernel.CenterWeight = (bHalfTexelPhase ? 2.0f * Weights[0] : Weights[0]) / TotalWeight;

			for (int32 Index = Radius; Index > 0; Index -= bUsePairedTaps ? 2 : 1)
			{
				float Weight = Weights[Index];
				float Offset = static_cast<float>(Index) + (bHalfTexelPhase ? 0.5f : 0.0f);

				if (bUsePairedTaps && Index > 1)
				{
					Weight += Weights[Index - 1];
					Offset -= Weights[Index - 1] / Weight;
				}

				Kernel.Samples[Kernel.SampleCount++] = { Offset, Weight / TotalWeight };
			}

			return Kernel;
		}

		class FGaussianBlurKernelTable
		{
		public:
			FGaussianBlurKernelTable()
			{
				for (int32 Radius = 0; Radius <= UCompositePassBlur::MaxRadius; ++Radius)
				{
					for (int32 ModeIndex = 0; ModeIndex < static_cast<int32>(EGaussianBlurSamplingMode::Count); ++ModeIndex)
					{
						Kernels[Radius][ModeIndex] = MakeGaussianBlurKernel(Radius, static_cast<EGaussianBlurSamplingMode>(ModeIndex));
					}
				}
			}

			const FGaussianBlurKernel& Get(int32 Radius, EGaussianBlurSamplingMode SamplingMode) const
			{
				check(Radius >= 0 && Radius <= UCompositePassBlur::MaxRadius);

				return Kernels[Radius][static_cast<int32>(SamplingMode)];
			}

		private:
			FGaussianBlurKernel Kernels[UCompositePassBlur::MaxRadius + 1][static_cast<int32>(EGaussianBlurSamplingMode::Count)];
		};

		// Initialize at module load so concurrent views only read immutable kernels.
		// Texel offsets keep the table independent of texture extent and blur direction.
		const FGaussianBlurKernelTable GGaussianBlurKernels;
	}

	FPassTexture FCompositePassBlurProxy::Add(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const FPassInputArray& Inputs,
		const FPassContext& PassContext) const
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeBlur, "Composite.Blur");

		check(ValidateInputs(Inputs));

		const UE::CompositeCore::FResourceMetadata& Metadata = Inputs[0].Metadata;
		const FScreenPassTexture& InputTexture = Inputs[0].Texture;

		// Details-panel clamps do not apply to Blueprint/Sequencer or direct render-thread proxies.
		const FIntPoint ClampedRadius(
			FMath::Clamp(Radius.X, 0, UCompositePassBlur::MaxRadius),
			FMath::Clamp(Radius.Y, 0, UCompositePassBlur::MaxRadius));
		const EEncoding FilterEncoding = (bFilterInLinearSpace && !bAlphaOnly) ? Metadata.Encoding : EEncoding::Linear;
		const bool bRunHorizontal = ClampedRadius.X > 0;

		// Resizing encoded input in a preliminary draw amortizes decoding across horizontal taps.
		const bool bRunVertical = ClampedRadius.Y > 0
			|| (InputTexture.ViewRect.Size() != PassContext.OutputViewRect.Size()
				&& (!bRunHorizontal || FilterEncoding != EEncoding::Linear));

		if (!bRunVertical && !bRunHorizontal)
		{
			if (Inputs.OverrideOutput.IsValid())
			{
				FScreenPassRenderTarget PassThrough = Inputs.OverrideOutput;
				AddDrawTexturePass(GraphBuilder, InView, InputTexture, PassThrough);
				return FPassTexture{ MoveTemp(PassThrough), Metadata };
			}
			return Inputs[0];
		}

		const EPixelFormat InputFormat = InputTexture.Texture->Desc.Format;
		const bool bUseFullPrecision = InputFormat == PF_A32B32G32R32F;
		const EPixelFormat IntermediateFormat = GetIntermediateFormat(InputFormat);

		FScreenPassRenderTarget Output = Inputs.OverrideOutput;
		if (!Output.IsValid())
		{
			const EPixelFormat OutputFormat = bUseFullPrecision ? InputFormat : PF_Unknown;

			Output = CreateOutputRenderTarget(GraphBuilder, InView, PassContext.OutputViewRect,
				InputTexture.Texture->Desc, TEXT("CompositePassBlurOutput"), OutputFormat);
		}

		FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());
		FCompositePassBlurShader::FPermutationDomain PermutationVector;
		PermutationVector.Set<FCompositePassBlurShader::FAlphaOnlyDim>(bAlphaOnly);

		const float Gamma = InView.Family->RenderTarget->GetDisplayGamma();
		const FVector2f DisplayGamma(Gamma, 1.0f / Gamma);

		const auto AddAxis = [&GraphBuilder, GlobalShaderMap, PermutationVector, DisplayGamma](
			const FScreenPassTexture& Source,
			const FScreenPassRenderTarget& Destination,
			bool bVertical,
			int32 AxisRadius,
			EEncoding ReadEncoding,
			EEncoding WriteEncoding)
		{
			// Encoded texels must be decoded before any interpolation, including a radius-zero
			// resize. The shader reconstructs between point taps when view sizes differ.
			FRHISamplerState* Sampler = ReadEncoding != EEncoding::Linear
				? TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI()
				: TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();

			FCompositePassBlurShader::FParameters* Parameters = GraphBuilder.AllocParameters<FCompositePassBlurShader::FParameters>();
			Parameters->Input = GetScreenPassTextureInput(Source, Sampler);
			Parameters->SvPositionToInputTextureUV = (
				FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Destination), FScreenTransform::ETextureBasis::TexelPosition, FScreenTransform::ETextureBasis::ViewportUV) *
				FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Source), FScreenTransform::ETextureBasis::ViewportUV, FScreenTransform::ETextureBasis::TextureUV));

			Parameters->WriteEncoding = static_cast<uint32>(WriteEncoding);
			// Decoding can exceed the FP16 range, so bound it when the result stays linear in FP16.
			Parameters->bClampToHalf = ReadEncoding != EEncoding::Linear && WriteEncoding == EEncoding::Linear
				&& Destination.Texture->Desc.Format == PF_FloatRGBA;

			FCompositePassBlurShader::FPermutationDomain AxisPermutation = PermutationVector;
			AxisPermutation.Set<FCompositePassBlurShader::FReadEncodingDim>(static_cast<int32>(ReadEncoding));
			AxisPermutation.Set<FCompositePassBlurShader::FReconstructionDim>(
				GetInputReconstructionMask(Source.ViewRect.Size(), Destination.ViewRect.Size(), ReadEncoding));
			TShaderMapRef<FCompositePassBlurShader> PixelShader(GlobalShaderMap, AxisPermutation);
			Parameters->DisplayGamma = DisplayGamma;

			const int32 SourceLength = bVertical ? Source.ViewRect.Height() : Source.ViewRect.Width();
			const int32 DestinationLength = bVertical ? Destination.ViewRect.Height() : Destination.ViewRect.Width();
			const bool bUsePairedTaps = ReadEncoding == EEncoding::Linear && SourceLength % DestinationLength == 0;
			const bool bHalfTexelPhase = bUsePairedTaps && (SourceLength / DestinationLength) % 2 == 0;

			const EGaussianBlurSamplingMode SamplingMode = !bUsePairedTaps
				? EGaussianBlurSamplingMode::Separate
				: (bHalfTexelPhase ? EGaussianBlurSamplingMode::PairedHalfTexel : EGaussianBlurSamplingMode::Paired);
			const FGaussianBlurKernel& Kernel = GGaussianBlurKernels.Get(AxisRadius, SamplingMode);

			Parameters->CenterWeight = Kernel.CenterWeight;
			Parameters->SampleCount = Kernel.SampleCount;

			const FVector2f TexelStep = bVertical
				? FVector2f(0.0f, 1.0f / Source.Texture->Desc.Extent.Y)
				: FVector2f(1.0f / Source.Texture->Desc.Extent.X, 0.0f);

			for (uint32 Index = 0; Index < Kernel.SampleCount; ++Index)
			{
				const FGaussianBlurSample& Sample = Kernel.Samples[Index];

				Parameters->Samples[Index] = FVector4f(
					TexelStep.X * Sample.Offset, TexelStep.Y * Sample.Offset, Sample.Weight, 0.0f);
			}

			Parameters->RenderTargets[0] = Destination.GetRenderTargetBinding();

			FPixelShaderUtils::AddFullscreenPass(
				GraphBuilder, GlobalShaderMap,
				RDG_EVENT_NAME("Composite.Blur.%s (%dx%d)",
					AxisRadius == 0 ? TEXT("Decode/Resize") : (bVertical ? TEXT("Vertical") : TEXT("Horizontal")),
					Destination.ViewRect.Width(), Destination.ViewRect.Height()),
				PixelShader, Parameters, Destination.ViewRect);
		};

		FScreenPassTexture FilterInput = InputTexture;
		EEncoding ReadEncoding = FilterEncoding;

		const int32 FirstRadius = bRunVertical ? ClampedRadius.Y : ClampedRadius.X;
		const FIntPoint SourceSize = InputTexture.ViewRect.Size();
		const FIntPoint FirstOutputSize = bRunVertical && bRunHorizontal
			? FIntPoint(SourceSize.X, Output.ViewRect.Height())
			: Output.ViewRect.Size();

		const uint32 ReconstructionMask = GetInputReconstructionMask(SourceSize, FirstOutputSize, FilterEncoding);
		const int32 DecodedTaps = (2 * FirstRadius + 1)
			* ((ReconstructionMask & 1) ? 2 : 1) * ((ReconstructionMask & 2) ? 2 : 1);

		const double DecodedSampleCount = static_cast<double>(FirstOutputSize.X) * FirstOutputSize.Y * DecodedTaps;
		const double SourceTexelCount = static_cast<double>(SourceSize.X) * SourceSize.Y;

		const int32 FirstSourceLength = bRunVertical ? SourceSize.Y : SourceSize.X;
		const int32 FirstOutputLength = bRunVertical ? FirstOutputSize.Y : FirstOutputSize.X;
		const bool bCanPairFirstAxis = FirstSourceLength % FirstOutputLength == 0;

		// Wider predecode textures need reconstruction and paired taps to offset their cost.
		const bool bAllowPredecode = !bUseFullPrecision || (ReconstructionMask != 0 && bCanPairFirstAxis);
		const double MinDecodedSamplesPerSourceTexel = bUseFullPrecision ? 32.0 : 16.0;

		if (FilterEncoding != EEncoding::Linear && FirstRadius >= 4 && bAllowPredecode
			&& DecodedSampleCount >= MinDecodedSamplesPerSourceTexel * SourceTexelCount)
		{
			// Decode once at source resolution, so the blur can reuse linear samples and pair taps.
			const FIntPoint DecodedSize = InputTexture.ViewRect.Size();
			const FRDGTextureDesc DecodedDesc = FRDGTextureDesc::Create2D(
				DecodedSize, IntermediateFormat, FClearValueBinding::Black,
				TexCreate_RenderTargetable | TexCreate_ShaderResource);
			const FScreenPassRenderTarget Decoded(
				GraphBuilder.CreateTexture(DecodedDesc, TEXT("CompositePassBlurDecoded")),
				FIntRect(FIntPoint::ZeroValue, DecodedSize), ERenderTargetLoadAction::ENoAction);

			AddAxis(InputTexture, Decoded, false, 0, FilterEncoding, EEncoding::Linear);

			FilterInput = Decoded;
			ReadEncoding = EEncoding::Linear;
		}

		if (bRunVertical && bRunHorizontal)
		{
			// Keep X in source pixels until its blur runs, so both radii use the same units.
			const FIntPoint IntermediateSize(InputTexture.ViewRect.Width(), Output.ViewRect.Height());
			const FRDGTextureDesc IntermediateDesc = FRDGTextureDesc::Create2D(
				IntermediateSize, IntermediateFormat, FClearValueBinding::Black,
				TexCreate_RenderTargetable | TexCreate_ShaderResource);
			const FScreenPassRenderTarget Intermediate(
				GraphBuilder.CreateTexture(IntermediateDesc, TEXT("CompositePassBlurIntermediate")),
				FIntRect(FIntPoint::ZeroValue, IntermediateSize), ERenderTargetLoadAction::ENoAction);

			AddAxis(FilterInput, Intermediate, true, ClampedRadius.Y, ReadEncoding, EEncoding::Linear);
			AddAxis(Intermediate, Output, false, ClampedRadius.X, EEncoding::Linear, FilterEncoding);
		}
		else
		{
			AddAxis(FilterInput, Output, bRunVertical, FirstRadius, ReadEncoding, FilterEncoding);
		}

		return UE::CompositeCore::FPassTexture{ MoveTemp(Output), Metadata };
	}
}

UCompositePassBlur::UCompositePassBlur(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, Method(ECompositePassBlurMethod::Gaussian)
	, RadiusXY(1, 1)
	, bAlphaOnly(false)
	, bFilterInLinearSpace(true)
{
}

UCompositePassBlur::~UCompositePassBlur() = default;

void UCompositePassBlur::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (Radius_DEPRECATED > 0)
	{
		RadiusXY = FIntPoint(Radius_DEPRECATED, Radius_DEPRECATED);
		Radius_DEPRECATED = 0;
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif
}

bool UCompositePassBlur::GetIsActive() const
{
	return Super::GetIsActive() && (RadiusXY.X > 0 || RadiusXY.Y > 0);
}

FCompositeCorePassProxy* UCompositePassBlur::GetProxy(
	const UE::CompositeCore::FPassInputDecl& InputDecl,
	FCompositeTraversalContext& InContext,
	FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	using namespace UE::Composite::Private;

	FCompositePassBlurProxy* Proxy = InFrameAllocator.Create<FCompositePassBlurProxy>(UE::CompositeCore::FPassInputDeclArray{ InputDecl });
	Proxy->Radius = RadiusXY;
	Proxy->bAlphaOnly = bAlphaOnly;
	Proxy->bFilterInLinearSpace = bFilterInLinearSpace;

	return Proxy;
}

