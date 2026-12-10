// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassSegmentation.h"

#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeRDG.h"
#include "NNETypes.h"

#include "CompositeModule.h"
#include "Passes/CompositeCorePassProxy.h"
#include "Passes/CompositePassResample.h"
#include "RenderGraphUtils.h"
#include "RHIGlobals.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderCompilerCore.h"
#include "PixelShaderUtils.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "UnrealClient.h"
#include "Algo/Compare.h"

DECLARE_GPU_STAT_NAMED(FCompositeSegmentation, TEXT("Composite.Segmentation"));
DECLARE_GPU_STAT_NAMED(FCompositeSegPreprocess, TEXT("Composite.Seg.Preprocess"));
DECLARE_GPU_STAT_NAMED(FCompositeSegInference, TEXT("Composite.Seg.Inference"));
DECLARE_GPU_STAT_NAMED(FCompositeSegPostprocess, TEXT("Composite.Seg.Postprocess"));
DECLARE_GPU_STAT_NAMED(FCompositeSegComposite, TEXT("Composite.Seg.AlphaComposite"));

// =============================================================================
// Preprocess Shader: Texture -> CHW float buffer with letterbox + ImageNet norm
// =============================================================================
class FSegPreprocessCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSegPreprocessCS);
	SHADER_USE_PARAMETER_STRUCT(FSegPreprocessCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, InputTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InputSampler)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, RWOutputBuffer)
		SHADER_PARAMETER(FUintVector2, ModelSize)
		SHADER_PARAMETER(FUintVector2, InputSize)
		SHADER_PARAMETER(float, Scale)
		SHADER_PARAMETER(FVector2f, Pad)
		SHADER_PARAMETER(FVector4f, InputUVRect)
		SHADER_PARAMETER(FVector2f, InputExtent)
		SHADER_PARAMETER(FVector4f, InputUVBounds)
		SHADER_PARAMETER(uint32, ReconstructionMask)
		SHADER_PARAMETER(uint32, TapCount)
		SHADER_PARAMETER(FVector3f, NormMean)
		SHADER_PARAMETER(FVector3f, NormStd)
		SHADER_PARAMETER(uint32, SourceEncoding)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		SHADER_PARAMETER(uint32, bInvertedAlpha)
		SHADER_PARAMETER(uint32, bInputIsPremultiplied)
	END_SHADER_PARAMETER_STRUCT()

	static inline void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.SetDefine(TEXT("TILE_SIZE"), ThreadGroupSize);
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		// The shared sRGB helpers use half types, which cannot represent decoded HDR highlights (as in Resample).
		// UE5 adaptation: UE6 uses CFLAG_ForceFullFloatPrecision; FullPrecisionInPS sets the same FORCE_FLOATS define for every stage.
		OutEnvironment.FullPrecisionInPS = true;
	}

	static const uint32 ThreadGroupSize = 16;

	/** Upper bound on taps per axis when reducing the view to model resolution; matches Resample's per-step reduction. */
	static const uint32 MaxTapCount = 8;
};
IMPLEMENT_GLOBAL_SHADER(FSegPreprocessCS, "/Plugin/Composite/Private/CompositeSegPreprocess.usf", "MainCS", SF_Compute);

// =============================================================================
// Postprocess Filter Shader: Resolve matching queries once per frame
// =============================================================================
class FSegFilterQueriesCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSegFilterQueriesCS);
	SHADER_USE_PARAMETER_STRUCT(FSegFilterQueriesCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, LabelsBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, TargetClasses)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWAcceptedQueryIndices)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWAcceptedQueryCount)
		SHADER_PARAMETER(uint32, NumQueries)
		SHADER_PARAMETER(uint32, NumClasses)
		SHADER_PARAMETER(uint32, NumTargetClasses)
		SHADER_PARAMETER(uint32, MaxAcceptedQueries)
		SHADER_PARAMETER(float, ConfThreshold)
	END_SHADER_PARAMETER_STRUCT()

	static inline void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.SetDefine(TEXT("TILE_SIZE"), ThreadGroupSize);
		OutEnvironment.SetDefine(TEXT("FILTER_PASS"), 1);
		OutEnvironment.SetDefine(TEXT("MASK_PASS"), 0);
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	}

	static const uint32 ThreadGroupSize = 64;
};
IMPLEMENT_GLOBAL_SHADER(FSegFilterQueriesCS, "/Plugin/Composite/Private/CompositeSegPostprocess.usf", "FilterCS", SF_Compute);

// =============================================================================
// Postprocess Mask Shader: Combine masks from accepted queries
// =============================================================================
class FSegPostprocessCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSegPostprocessCS);
	SHADER_USE_PARAMETER_STRUCT(FSegPostprocessCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, DetsBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, MasksBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, AcceptedQueryIndices)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, AcceptedQueryCount)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, RWMaskTexture)
		SHADER_PARAMETER(FUintVector2, OutputSize)
		SHADER_PARAMETER(FUintVector2, MaskSize)
		SHADER_PARAMETER(FUintVector2, ModelSize)
		SHADER_PARAMETER(FUintVector2, InputViewSize)
		SHADER_PARAMETER(uint32, NumQueries)
		SHADER_PARAMETER(uint32, MaxAcceptedQueries)
		SHADER_PARAMETER(float, MaskThreshold)
		SHADER_PARAMETER(float, Scale)
		SHADER_PARAMETER(FVector2f, Pad)
	END_SHADER_PARAMETER_STRUCT()

	static inline void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.SetDefine(TEXT("TILE_SIZE"), ThreadGroupSize);
		OutEnvironment.SetDefine(TEXT("FILTER_PASS"), 0);
		OutEnvironment.SetDefine(TEXT("MASK_PASS"), 1);
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	}

	static const uint32 ThreadGroupSize = 16;
};
IMPLEMENT_GLOBAL_SHADER(FSegPostprocessCS, "/Plugin/Composite/Private/CompositeSegPostprocess.usf", "MaskCS", SF_Compute);

// =============================================================================
// Alpha Composite Shader: Replace alpha with segmentation mask
// =============================================================================
class FSegAlphaCompositeCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSegAlphaCompositeCS);
	SHADER_USE_PARAMETER_STRUCT(FSegAlphaCompositeCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, InputTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InputSampler)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, MaskTexture)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWOutputTexture)
		SHADER_PARAMETER(FUintVector2, OutputSize)
		SHADER_PARAMETER(FVector4f, InputUVRect)
		SHADER_PARAMETER(FVector2f, InputExtent)
		SHADER_PARAMETER(FVector4f, InputUVBounds)
		SHADER_PARAMETER(uint32, ReconstructionMask)
		SHADER_PARAMETER(uint32, bInvertMask)
		SHADER_PARAMETER(uint32, bInvertedAlpha)
		SHADER_PARAMETER(uint32, SourceEncoding)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		SHADER_PARAMETER(uint32, bInputIsPremultiplied)
		SHADER_PARAMETER(uint32, bClampToHalf)
	END_SHADER_PARAMETER_STRUCT()

	static inline void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.SetDefine(TEXT("TILE_SIZE"), ThreadGroupSize);
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		// The shared sRGB helpers use half types, which cannot represent decoded HDR highlights (as in Resample).
		// UE5 adaptation: UE6 uses CFLAG_ForceFullFloatPrecision; FullPrecisionInPS sets the same FORCE_FLOATS define for every stage.
		OutEnvironment.FullPrecisionInPS = true;
	}

	static const uint32 ThreadGroupSize = 16;
};
IMPLEMENT_GLOBAL_SHADER(FSegAlphaCompositeCS, "/Plugin/Composite/Private/CompositeSegAlphaComposite.usf", "MainCS", SF_Compute);

// =============================================================================
// Helpers
// =============================================================================
namespace
{

FRDGBufferRef CreateNNEBuffer(FRDGBuilder& GraphBuilder, uint32 BytesPerElement, uint32 NumElements, const TCHAR* Name)
{
	FRDGBufferDesc Desc = FRDGBufferDesc::CreateBufferDesc(BytesPerElement, NumElements);
	Desc.Usage |= EBufferUsageFlags::NNE;
	return GraphBuilder.CreateBuffer(Desc, Name);
}

/** Logit whose sigmoid evaluates to zero, so it never passes a confidence threshold in [0, 1]. */
constexpr float RejectedLabelLogit = -1.0e30f;

/** Replaces non-finite values (possible from Blueprint or Sequencer) and clamps to the documented [0, 1] range. */
float SanitizeThreshold(float Value)
{
	return FMath::IsFinite(Value) ? FMath::Clamp(Value, 0.0f, 1.0f) : 0.5f;
}

/** FRDGBufferDesc::GetSize multiplies bytes per element by element count in uint32. */
constexpr uint64 MaxFloatBufferElements = MAX_uint32 / sizeof(float);

/**
 * Multiplies tensor dimensions, failing once the product exceeds the float buffer limit.
 * Each partial product stays at or below the limit before the next uint32 factor, so uint64 cannot wrap.
 */
bool GetFloatBufferElementCount(std::initializer_list<uint32> Dimensions, uint64& OutElementCount)
{
	OutElementCount = 1;
	for (const uint32 Dimension : Dimensions)
	{
		OutElementCount *= Dimension;
		if (OutElementCount > MaxFloatBufferElements)
		{
			return false;
		}
	}
	return true;
}

} // anonymous namespace

// =============================================================================
// Proxy Class
// =============================================================================
namespace UE::Composite
{

// ImageNet normalization constants
static const FVector3f ImageNetMean(0.485f, 0.456f, 0.406f);
static const FVector3f ImageNetStd(0.229f, 0.224f, 0.225f);

class FCompositePassSegmentationProxy : public FCompositeCorePassProxy
{
public:
	IMPLEMENT_COMPOSITE_PASS(FCompositePassSegmentationProxy);
	using FCompositeCorePassProxy::FCompositeCorePassProxy;

	TSharedPtr<FSegmentationModelState, ESPMode::ThreadSafe> ModelState;
	float ConfidenceThreshold = 0.5f;
	TArray<uint32> TargetClassIndices;
	float MaskThreshold = 0.5f;
	bool bInvertMask = false;
	bool bInputIsPremultiplied = true;

	// Model dimensions (from cached UObject members)
	uint32 ModelWidth = 0;
	uint32 ModelHeight = 0;
	uint32 NumQueries = 0;
	uint32 NumClasses = 0;
	uint32 MaskH = 0;
	uint32 MaskW = 0;

	UE::CompositeCore::FPassTexture Add(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const UE::CompositeCore::FPassInputArray& Inputs,
		const UE::CompositeCore::FPassContext& PassContext) const override
	{
		using namespace UE::CompositeCore;

		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeSegmentation, "Composite.Segmentation");

		check(ModelState.IsValid() && ModelState->Instance.IsValid());
		check(ValidateInputs(Inputs));

		const FResourceMetadata& Metadata = Inputs[0].Metadata;
		FScreenPassTexture InputTexture = Inputs[0].Texture;
		FIntRect InputViewRect = InputTexture.ViewRect;
		FIntPoint InputViewSize = InputViewRect.Size();
		const FScreenPassRenderTarget& OverrideOutput = Inputs.OverrideOutput;

		// Every early exit must still populate a requested override, which downstream code consumes directly.
		auto PassThrough = [&]() -> FPassTexture
		{
			if (OverrideOutput.IsValid())
			{
				FScreenPassRenderTarget Target = OverrideOutput;
				AddDrawTexturePass(GraphBuilder, InView, InputTexture, Target);
				return FPassTexture{ MoveTemp(Target), Metadata };
			}
			return FPassTexture{ InputTexture, Metadata };
		};

		// An empty view has nothing to segment, and the letterbox scale below divides by its size. Like Resample,
		// a supplied override is cleared to transparent rather than drawn from the empty input.
		if (InputViewSize.X <= 0 || InputViewSize.Y <= 0)
		{
			if (OverrideOutput.IsValid() && !OverrideOutput.ViewRect.IsEmpty())
			{
				FScreenPassRenderTarget Target = OverrideOutput;
				const FLinearColor ClearColor(0.0f, 0.0f, 0.0f, Metadata.bInvertedAlpha ? 1.0f : 0.0f);
				AddClearRenderTargetPass(GraphBuilder, Target.Texture, ClearColor, Target.ViewRect);
				return FPassTexture{ MoveTemp(Target), Metadata };
			}
			return FPassTexture{ InputTexture, Metadata };
		}

		// The ORT runtime requires SetInputTensorShapes on the thread that calls EnqueueRDG, which is this one.
		FSegmentationModelState& State = *ModelState;
		if (!State.bInputShapesSet && !State.bInputShapesFailed)
		{
			check(IsInRenderingThread());

			TArray<UE::NNE::FTensorShape> InputShapes;
			InputShapes.Add(UE::NNE::FTensorShape::Make({ 1u, 3u, ModelHeight, ModelWidth }));
			if (State.Instance->SetInputTensorShapes(InputShapes) == UE::NNE::IModelInstanceRDG::ESetInputTensorShapesStatus::Ok)
			{
				State.bInputShapesSet = true;
			}
			else
			{
				UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: Failed to set input tensor shapes. Passing input through.");
				State.bInputShapesFailed = true;
			}
		}

		if (!State.bInputShapesSet)
		{
			return PassThrough();
		}

		// As in the Dilation pass, the compute shader writes a UAV-only intermediate that is then transferred to the
		// render-targetable output: on D3D12, UAV writes onto render-targetable textures can race with the RHI thread
		// and corrupt the next graphics read. The explicit intermediate format always carries alpha for the mask.
		const FIntPoint OutputViewSize = OverrideOutput.IsValid() ? OverrideOutput.ViewRect.Size() : PassContext.OutputViewRect.Size();
		const EPixelFormat ComputeFormat = GetIntermediateFormat(InputTexture.Texture->Desc.Format);
		FRDGTextureRef ComputeTexture = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(OutputViewSize, ComputeFormat, FClearValueBinding::Black, TexCreate_UAV | TexCreate_ShaderResource),
			TEXT("Composite.Seg.AlphaCompositeCS"));

		// Maps a texture's ViewRect to UVs. Bilinear taps are clamped to the ViewRect's outer texel centers
		// so neighboring texture data cannot leak in.
		struct FSampledRect
		{
			FVector4f UVRect;
			FVector2f Extent;
			FVector4f UVBounds;
		};
		auto GetSampledRect = [](const FScreenPassTexture& Texture) -> FSampledRect
		{
			const FIntRect& ViewRect = Texture.ViewRect;
			const FVector2f Extent(Texture.Texture->Desc.Extent);
			return FSampledRect{
				FVector4f(ViewRect.Min.X / Extent.X, ViewRect.Min.Y / Extent.Y, ViewRect.Max.X / Extent.X, ViewRect.Max.Y / Extent.Y),
				Extent,
				FVector4f((ViewRect.Min.X + 0.5f) / Extent.X, (ViewRect.Min.Y + 0.5f) / Extent.Y,
					(ViewRect.Max.X - 0.5f) / Extent.X, (ViewRect.Max.Y - 0.5f) / Extent.Y) };
		};

		// Point taps are required whenever an axis is reconstructed from decoded taps (see CompositeSampleTexture).
		auto GetSamplerState = [](const FResourceMetadata& InMetadata, uint32 ReconstructionMask) -> FRHISamplerState*
		{
			return (ReconstructionMask != 0 || InMetadata.Filter == SF_Point)
				? TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI()
				: TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		};

		FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());
		const float Gamma = InView.Family->RenderTarget->GetDisplayGamma();
		const FVector2f DisplayGamma(Gamma, 1.0f / Gamma);

		// --- Stage 1: Preprocess (texture -> CHW buffer with ImageNet normalization) ---
		const uint32 InputPlaneSize = ModelWidth * ModelHeight;
		const uint32 InputBufferElements = 3 * InputPlaneSize;

		FRDGBufferRef InputBuffer = CreateNNEBuffer(GraphBuilder, sizeof(float), InputBufferElements, TEXT("Composite.Seg.InputBuffer"));

		// Compute letterbox parameters based on viewport size
		float ScaleX = static_cast<float>(ModelWidth) / static_cast<float>(InputViewSize.X);
		float ScaleY = static_cast<float>(ModelHeight) / static_cast<float>(InputViewSize.Y);
		float Scale = FMath::Min(ScaleX, ScaleY);
		float PadX = (ModelWidth - InputViewSize.X * Scale) * 0.5f;
		float PadY = (ModelHeight - InputViewSize.Y * Scale) * 0.5f;

		{
			RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeSegPreprocess, "Composite.Seg.Preprocess");

			const FIntPoint ContentSize(
				FMath::Max(1, FMath::RoundToInt32(InputViewSize.X * Scale)),
				FMath::Max(1, FMath::RoundToInt32(InputViewSize.Y * Scale)));

			// The shader averages at most MaxTapCount taps per axis. Larger reductions are first area-averaged by
			// the Resample pass, which chains reductions of at most 8x per step, so the taps cover each footprint.
			FPassTexture PreprocessInput{ InputTexture, Metadata };
			const FIntPoint ReducedSize(
				static_cast<int32>(FMath::Min<int64>(InputViewSize.X, static_cast<int64>(ContentSize.X) * FSegPreprocessCS::MaxTapCount)),
				static_cast<int32>(FMath::Min<int64>(InputViewSize.Y, static_cast<int64>(ContentSize.Y) * FSegPreprocessCS::MaxTapCount)));
			if (ReducedSize != InputViewSize)
			{
				UE::Composite::Private::FCompositePassResampleProxy Reduction(GetDefaultInputDeclArray());
				Reduction.Mode = ECompositePassResampleMode::Resolution;
				Reduction.TargetResolution = ReducedSize;
				Reduction.DownsampleFilter = ECompositeResamplingFilter::Box;
				Reduction.UpsampleFilter = ECompositeResamplingFilter::Box;

				FPassInputArray ReductionInputs;
				ReductionInputs.GetInputs().Add(Inputs[0]);
				// Resample's default output follows the scene color format, which may lack alpha. Preprocessing needs
				// alpha to unpremultiply, so the reduction writes into an intermediate that keeps it.
				const FRDGTextureDesc ReductionDesc = FRDGTextureDesc::Create2D(ReducedSize, GetIntermediateFormat(InputTexture.Texture->Desc.Format),
					FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource);
				ReductionInputs.OverrideOutput = FScreenPassRenderTarget(
					FScreenPassTexture(GraphBuilder.CreateTexture(ReductionDesc, TEXT("Composite.Seg.Reduction")), FIntRect(FIntPoint::ZeroValue, ReducedSize)),
					ERenderTargetLoadAction::ENoAction);
				FPassContext ReductionContext;
				ReductionContext.OutputViewRect = FIntRect(FIntPoint::ZeroValue, ReducedSize);
				PreprocessInput = Reduction.Add(GraphBuilder, InView, ReductionInputs, ReductionContext);
			}

			const FIntPoint PreprocessViewSize = PreprocessInput.Texture.ViewRect.Size();
			const float Footprint = FMath::Max(
				static_cast<float>(PreprocessViewSize.X) / ContentSize.X,
				static_cast<float>(PreprocessViewSize.Y) / ContentSize.Y);
			const uint32 TapCount = FMath::Clamp<uint32>(FMath::CeilToInt32(Footprint - UE_KINDA_SMALL_NUMBER), 1u, FSegPreprocessCS::MaxTapCount);

			// Letterbox padding is fractional, so taps rarely land on texel centers even on an axis whose size is
			// unchanged. Reconstruct both axes of non-linear input from decoded point taps.
			const FResourceMetadata& PreprocessMetadata = PreprocessInput.Metadata;
			const uint32 ReconstructionMask = (PreprocessMetadata.Filter != SF_Point && PreprocessMetadata.Encoding != EEncoding::Linear) ? 3u : 0u;
			const FSampledRect PreprocessRect = GetSampledRect(PreprocessInput.Texture);

			TShaderMapRef<FSegPreprocessCS> ComputeShader(GlobalShaderMap);
			FSegPreprocessCS::FParameters* Params = GraphBuilder.AllocParameters<FSegPreprocessCS::FParameters>();
			Params->InputTexture = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(PreprocessInput.Texture.Texture));
			Params->InputSampler = GetSamplerState(PreprocessMetadata, ReconstructionMask);
			Params->ReconstructionMask = ReconstructionMask;
			Params->RWOutputBuffer = GraphBuilder.CreateUAV(FRDGBufferUAVDesc(InputBuffer, PF_R32_FLOAT));
			Params->ModelSize = FUintVector2(ModelWidth, ModelHeight);
			Params->InputSize = FUintVector2(InputViewSize.X, InputViewSize.Y);
			Params->Scale = Scale;
			Params->Pad = FVector2f(PadX, PadY);
			Params->InputUVRect = PreprocessRect.UVRect;
			Params->InputExtent = PreprocessRect.Extent;
			Params->InputUVBounds = PreprocessRect.UVBounds;
			Params->TapCount = TapCount;
			Params->NormMean = ImageNetMean;
			Params->NormStd = ImageNetStd;
			Params->SourceEncoding = static_cast<uint32>(PreprocessMetadata.Encoding);
			Params->DisplayGamma = DisplayGamma;
			Params->bInvertedAlpha = static_cast<uint32>(PreprocessMetadata.bInvertedAlpha);
			Params->bInputIsPremultiplied = static_cast<uint32>(bInputIsPremultiplied);

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("Composite.Seg.Preprocess"),
				ComputeShader,
				Params,
				FComputeShaderUtils::GetGroupCount(FIntVector(ModelWidth, ModelHeight, 1), FSegPreprocessCS::ThreadGroupSize));
		}

		// --- Stage 2: NNE Inference ---
		// RF-DETR-Seg outputs: dets [1, N, 4], labels [1, N, NumClasses], masks [1, N, MaskH, MaskW]
		FRDGBufferRef DetsBuffer = CreateNNEBuffer(GraphBuilder, sizeof(float), NumQueries * 4, TEXT("Composite.Seg.DetsBuffer"));
		FRDGBufferRef LabelsBuffer = CreateNNEBuffer(GraphBuilder, sizeof(float), NumQueries * NumClasses, TEXT("Composite.Seg.LabelsBuffer"));

		// The ORT runtime reports EnqueueRDG success when it schedules inference; a later failure is only logged.
		// Seed labels with a logit whose sigmoid is zero, so a failed run accepts no queries and yields an empty mask.
		AddClearUAVFloatPass(GraphBuilder, GraphBuilder.CreateUAV(FRDGBufferUAVDesc(LabelsBuffer, PF_R32_FLOAT)), RejectedLabelLogit);
		FRDGBufferRef MasksBuffer = CreateNNEBuffer(GraphBuilder, sizeof(float), NumQueries * MaskH * MaskW, TEXT("Composite.Seg.MasksBuffer"));

		{
			RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeSegInference, "Composite.Seg.Inference");
			TArray<UE::NNE::FTensorBindingRDG> InputBindings;
			InputBindings.Add({ InputBuffer });

			TArray<UE::NNE::FTensorBindingRDG> OutputBindings;
			OutputBindings.Add({ DetsBuffer });
			OutputBindings.Add({ LabelsBuffer });
			OutputBindings.Add({ MasksBuffer });

			UE::NNE::IModelInstanceRDG::EEnqueueRDGStatus Status = State.Instance->EnqueueRDG(GraphBuilder, InputBindings, OutputBindings);
			if (Status != UE::NNE::IModelInstanceRDG::EEnqueueRDGStatus::Ok)
			{
				UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: EnqueueRDG failed. Passing input through.");
				return PassThrough();
			}
		}

		// --- Stage 3: Postprocess ---
		// Upload the resolved target-class logit indices and filter matching queries once.
		FRDGBufferRef TargetClassesBuffer = CreateVertexBuffer(
			GraphBuilder,
			TEXT("Composite.Seg.TargetClasses"),
			FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), TargetClassIndices.Num()),
			TargetClassIndices.GetData(),
			TargetClassIndices.Num() * sizeof(uint32));
		FRDGBufferRef AcceptedQueryIndicesBuffer = GraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumQueries),
			TEXT("Composite.Seg.AcceptedQueryIndices"));
		FRDGBufferRef AcceptedQueryCountBuffer = GraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1),
			TEXT("Composite.Seg.AcceptedQueryCount"));
		AddClearUAVPass(
			GraphBuilder,
			GraphBuilder.CreateUAV(FRDGBufferUAVDesc(AcceptedQueryCountBuffer, PF_R32_UINT)),
			0u);

		{
			RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeSegPostprocess, "Composite.Seg.FilterQueries");
			TShaderMapRef<FSegFilterQueriesCS> ComputeShader(GlobalShaderMap);
			FSegFilterQueriesCS::FParameters* Params = GraphBuilder.AllocParameters<FSegFilterQueriesCS::FParameters>();
			Params->LabelsBuffer = GraphBuilder.CreateSRV(FRDGBufferSRVDesc(LabelsBuffer, PF_R32_FLOAT));
			Params->TargetClasses = GraphBuilder.CreateSRV(FRDGBufferSRVDesc(TargetClassesBuffer, PF_R32_UINT));
			Params->RWAcceptedQueryIndices = GraphBuilder.CreateUAV(FRDGBufferUAVDesc(AcceptedQueryIndicesBuffer, PF_R32_UINT));
			Params->RWAcceptedQueryCount = GraphBuilder.CreateUAV(FRDGBufferUAVDesc(AcceptedQueryCountBuffer, PF_R32_UINT));
			Params->NumQueries = NumQueries;
			Params->NumClasses = NumClasses;
			Params->NumTargetClasses = static_cast<uint32>(TargetClassIndices.Num());
			Params->MaxAcceptedQueries = NumQueries;
			Params->ConfThreshold = ConfidenceThreshold;

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("Composite.Seg.FilterQueries"),
				ComputeShader,
				Params,
				FComputeShaderUtils::GetGroupCount(FIntVector(NumQueries, 1, 1), FSegFilterQueriesCS::ThreadGroupSize));
		}

		// Combine masks only for the accepted queries.
		FRDGTextureDesc MaskDesc = FRDGTextureDesc::Create2D(
			OutputViewSize,
			PF_R32_FLOAT,
			FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_UAV);
		FRDGTextureRef MaskTexture = GraphBuilder.CreateTexture(MaskDesc, TEXT("Composite.Seg.Mask"));

		{
			RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeSegPostprocess, "Composite.Seg.CombineMasks");
			TShaderMapRef<FSegPostprocessCS> ComputeShader(GlobalShaderMap);
			FSegPostprocessCS::FParameters* Params = GraphBuilder.AllocParameters<FSegPostprocessCS::FParameters>();
			Params->DetsBuffer = GraphBuilder.CreateSRV(FRDGBufferSRVDesc(DetsBuffer, PF_R32_FLOAT));
			Params->MasksBuffer = GraphBuilder.CreateSRV(FRDGBufferSRVDesc(MasksBuffer, PF_R32_FLOAT));
			Params->AcceptedQueryIndices = GraphBuilder.CreateSRV(FRDGBufferSRVDesc(AcceptedQueryIndicesBuffer, PF_R32_UINT));
			Params->AcceptedQueryCount = GraphBuilder.CreateSRV(FRDGBufferSRVDesc(AcceptedQueryCountBuffer, PF_R32_UINT));
			Params->RWMaskTexture = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(MaskTexture));
			Params->OutputSize = FUintVector2(OutputViewSize.X, OutputViewSize.Y);
			Params->MaskSize = FUintVector2(MaskW, MaskH);
			Params->ModelSize = FUintVector2(ModelWidth, ModelHeight);
			Params->InputViewSize = FUintVector2(InputViewSize.X, InputViewSize.Y);
			Params->NumQueries = NumQueries;
			Params->MaxAcceptedQueries = NumQueries;
			Params->MaskThreshold = MaskThreshold;
			Params->Scale = Scale;
			Params->Pad = FVector2f(PadX, PadY);

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("Composite.Seg.CombineMasks"),
				ComputeShader,
				Params,
				FComputeShaderUtils::GetGroupCount(FIntVector(OutputViewSize.X, OutputViewSize.Y, 1), FSegPostprocessCS::ThreadGroupSize));
		}

		// --- Stage 4: Alpha Composite ---
		{
			RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeSegComposite, "Composite.Seg.AlphaComposite");
			TShaderMapRef<FSegAlphaCompositeCS> ComputeShader(GlobalShaderMap);
			FSegAlphaCompositeCS::FParameters* Params = GraphBuilder.AllocParameters<FSegAlphaCompositeCS::FParameters>();
			Params->InputTexture = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(InputTexture.Texture));
			// Resized non-linear inputs are reconstructed from decoded point taps, matching the other Composite passes.
			const uint32 ReconstructionMask = Metadata.Filter == SF_Point
				? 0u
				: GetInputReconstructionMask(InputViewSize, OutputViewSize, Metadata.Encoding);
			const FSampledRect InputRect = GetSampledRect(InputTexture);
			Params->InputSampler = GetSamplerState(Metadata, ReconstructionMask);
			Params->ReconstructionMask = ReconstructionMask;
			Params->MaskTexture = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(MaskTexture));
			Params->RWOutputTexture = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(ComputeTexture));
			Params->OutputSize = FUintVector2(OutputViewSize.X, OutputViewSize.Y);
			Params->InputUVRect = InputRect.UVRect;
			Params->InputExtent = InputRect.Extent;
			Params->InputUVBounds = InputRect.UVBounds;
			Params->bInvertMask = bInvertMask ? 1u : 0u;
			Params->bInvertedAlpha = static_cast<uint32>(Metadata.bInvertedAlpha);
			Params->SourceEncoding = static_cast<uint32>(Metadata.Encoding);
			Params->DisplayGamma = DisplayGamma;
			Params->bInputIsPremultiplied = static_cast<uint32>(bInputIsPremultiplied);
			// Unlike passes that re-premultiply by the input alpha, replacing alpha can amplify RGB by 1 / alpha, so even
			// encoded output can exceed FP16. The shader bounds the encoded result, which keeps representable HDR values.
			Params->bClampToHalf = ComputeFormat == PF_FloatRGBA;

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("Composite.Seg.AlphaComposite"),
				ComputeShader,
				Params,
				FComputeShaderUtils::GetGroupCount(FIntVector(OutputViewSize.X, OutputViewSize.Y, 1), FSegAlphaCompositeCS::ThreadGroupSize));
		}

		FScreenPassRenderTarget Output = OverrideOutput.IsValid()
			? OverrideOutput
			: CreateOutputRenderTarget(GraphBuilder, InView, PassContext.OutputViewRect, InputTexture.Texture->Desc, TEXT("Composite.Seg.Output"), ComputeFormat);

		// As in the Dilation pass, a matching target receives a copy; a differently formatted override needs a draw.
		if (Output.Texture->Desc.Format == ComputeFormat)
		{
			FRHICopyTextureInfo CopyInfo;
			CopyInfo.Size = FIntVector(OutputViewSize.X, OutputViewSize.Y, 1);
			CopyInfo.DestPosition = FIntVector(Output.ViewRect.Min.X, Output.ViewRect.Min.Y, 0);
			AddCopyTexturePass(GraphBuilder, ComputeTexture, Output.Texture, CopyInfo);
		}
		else
		{
			AddDrawTexturePass(GraphBuilder, InView, FScreenPassTexture(ComputeTexture, FIntRect(FIntPoint::ZeroValue, OutputViewSize)), Output);
		}

		return FPassTexture{ MoveTemp(Output), Metadata };
	}
};

} // namespace UE::Composite

// =============================================================================
// UObject Implementation
// =============================================================================

UCompositePassSegmentation::UCompositePassSegmentation(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UCompositePassSegmentation::~UCompositePassSegmentation() = default;

bool UCompositePassSegmentation::GetIsActive() const
{
	UpdateModelDataCache();
	if (!Super::GetIsActive() || ModelData == nullptr || bModelCreationFailed)
	{
		return false;
	}

	// GetProxy returns null without a usable class, so the pass must not claim to be active either.
	// Before the model loads its class count is unknown, so any selection counts.
	//
	// Known limitation, kept deliberately: until the first GetProxy attempts model creation, an incompatible model
	// or a missing runtime still reports active. Plates choose their last pass by activity, so on that first frame
	// the preceding passes' output can be lost. The failure is then cached and later frames are correct. Loading the
	// model here would avoid it, but GetIsActive stays a cheap property check in every other pass, and loading on
	// assignment would miss Blueprint and Sequencer writes.
	return ModelState.IsValid()
		? !ResolveTargetClassIndices(false).IsEmpty()
		: RFDETRSettings.TargetClasses.Num() > (RFDETRSettings.TargetClasses.Contains(ECompositeSegClass::None) ? 1 : 0);
}

void UCompositePassSegmentation::UpdateModelDataCache() const
{
	const UNNEModelData* CurrentModelData = ModelData.Get();
	const FGuid CurrentFileId = CurrentModelData != nullptr ? CurrentModelData->GetFileId() : FGuid();
	// Target runtimes change which runtimes may load the asset without changing its file ID.
	const TConstArrayView<FString> CurrentTargetRuntimes = CurrentModelData != nullptr ? CurrentModelData->GetTargetRuntimes() : TConstArrayView<FString>();
	if (CachedModelData != TWeakObjectPtr<UNNEModelData>(ModelData.Get()) || CachedModelFileId != CurrentFileId
		|| !Algo::Compare(CachedTargetRuntimes, CurrentTargetRuntimes))
	{
		ResetModelInstance();
	}
}

void UCompositePassSegmentation::ResetModelInstance() const
{
	// Render proxies keep their own reference, so in-flight frames finish with the old instance.
	ModelState.Reset();
	CachedModelData = ModelData;
	CachedModelFileId = ModelData != nullptr ? ModelData->GetFileId() : FGuid();
	CachedTargetRuntimes = ModelData != nullptr ? TArray<FString>(ModelData->GetTargetRuntimes()) : TArray<FString>();
	bModelCreationFailed = false;
	CachedModelWidth = 0;
	CachedModelHeight = 0;
	CachedNumQueries = 0;
	CachedNumClasses = 0;
	CachedMaskH = 0;
	CachedMaskW = 0;
}

TArray<uint32> UCompositePassSegmentation::ResolveTargetClassIndices(bool bLogInvalid) const
{
	TArray<uint32> ResolvedClassIndices;
	ResolvedClassIndices.Reserve(RFDETRSettings.TargetClasses.Num());
	for (const ECompositeSegClass ClassEnum : RFDETRSettings.TargetClasses)
	{
		// None is hidden from the picker but is the default for an unconnected Blueprint enum, and logit 0 is unused.
		if (ClassEnum == ECompositeSegClass::None)
		{
			continue;
		}

		const uint32 Index = static_cast<uint32>(ClassEnum);
		if (Index < CachedNumClasses)
		{
			ResolvedClassIndices.AddUnique(Index);
		}
		else if (bLogInvalid)
		{
			UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: Class logit index %u is out of range [0, %u). Ignored.",
				Index, CachedNumClasses);
		}
	}

	ResolvedClassIndices.Sort();
	return ResolvedClassIndices;
}

bool UCompositePassSegmentation::TryCreateModelInstance() const
{
	using namespace UE::NNE;

	// Get the RDG runtime. The native HLSL RDG runtime was evaluated but cannot compile
	// RF-DETR (missing Tile/Expand/ConstantOfShape/TopK), so ORT DirectML is used.
	TWeakInterfacePtr<INNERuntimeRDG> Runtime = GetRuntime<INNERuntimeRDG>(FString(TEXT("NNERuntimeORTDml")));
	if (!Runtime.IsValid())
	{
		UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: NNERuntimeORTDml not available.");
		bModelCreationFailed = true;
		return false;
	}

	// Check compatibility
	if (Runtime->CanCreateModelRDG(ModelData) != EResultStatus::Ok)
	{
		UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: Runtime cannot create RDG model from provided ModelData.");
		bModelCreationFailed = true;
		return false;
	}

	// Create model
	TSharedPtr<IModelRDG> Model = Runtime->CreateModelRDG(ModelData);
	if (!Model.IsValid())
	{
		UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: Failed to create RDG model.");
		bModelCreationFailed = true;
		return false;
	}

	// Create model instance
	TSharedPtr<IModelInstanceRDG> Instance = Model->CreateModelInstanceRDG();
	if (!Instance.IsValid())
	{
		UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: Failed to create RDG model instance.");
		bModelCreationFailed = true;
		return false;
	}

	// Read model input dimensions from tensor descriptor
	TConstArrayView<FTensorDesc> InputDescs = Instance->GetInputTensorDescs();
	if (InputDescs.Num() != 1)
	{
		UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: Expected 1 input tensor, got %d.", InputDescs.Num());
		bModelCreationFailed = true;
		return false;
	}

	// Extract model resolution from input shape: [1, 3, H, W]
	// Use the shape from the descriptor to determine the fixed input size.
	TConstArrayView<int32> InputShape = InputDescs[0].GetShape().GetData();
	if (InputShape.Num() != 4 || InputShape[0] != 1 || InputShape[1] != 3 || InputShape[2] <= 0 || InputShape[3] <= 0)
	{
		UE_LOGF(LogComposite, Warning,
			"CompositePassSegmentation: Input tensor shape mismatch. Expected [1, 3, H, W] with positive H and W, got rank %d.",
			InputShape.Num());
		bModelCreationFailed = true;
		return false;
	}

	const uint32 InModelHeight = static_cast<uint32>(InputShape[2]);
	const uint32 InModelWidth = static_cast<uint32>(InputShape[3]);

	// Validate output tensors: expect 3 (dets, labels, masks)
	TConstArrayView<FTensorDesc> OutputDescs = Instance->GetOutputTensorDescs();
	if (OutputDescs.Num() != 3)
	{
		UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: Expected 3 output tensors (dets, labels, masks), got %d.", OutputDescs.Num());
		bModelCreationFailed = true;
		return false;
	}

	// Buffers and shaders read and write float32. ORT binds storage by the model's element type and does not
	// validate caller buffer sizes, so any other element type would corrupt results or overrun buffers.
	const FTensorDesc* const TensorDescs[] = { &InputDescs[0], &OutputDescs[0], &OutputDescs[1], &OutputDescs[2] };
	for (const FTensorDesc* TensorDesc : TensorDescs)
	{
		if (TensorDesc->GetDataType() != ENNETensorDataType::Float)
		{
			UE_LOGF(LogComposite, Warning,
				"CompositePassSegmentation: Tensor '%ls' must be float32, got element type %d.",
				*TensorDesc->GetName(), static_cast<int32>(TensorDesc->GetDataType()));
			bModelCreationFailed = true;
			return false;
		}
	}

	// Output dimensions come from the fixed descriptors. Input shapes are set on the render thread before
	// the first enqueue, so concrete output shapes are not available here.
	const TConstArrayView<int32> DetDesc = OutputDescs[0].GetShape().GetData();
	const TConstArrayView<int32> LabelsDesc = OutputDescs[1].GetShape().GetData();
	const TConstArrayView<int32> MasksDesc = OutputDescs[2].GetShape().GetData();

	if (DetDesc.Num() != 3 || LabelsDesc.Num() != 3 || MasksDesc.Num() != 4)
	{
		UE_LOGF(LogComposite, Warning,
			"CompositePassSegmentation: Output descriptor rank mismatch. Expected dets rank 3, labels rank 3, masks rank 4; got %d, %d, %d.",
			DetDesc.Num(), LabelsDesc.Num(), MasksDesc.Num());
		bModelCreationFailed = true;
		return false;
	}

	if (DetDesc[0] != 1 || DetDesc[1] <= 0 || DetDesc[2] != 4
		|| LabelsDesc[0] != 1 || LabelsDesc[1] != DetDesc[1] || LabelsDesc[2] <= 0
		|| MasksDesc[0] != 1 || MasksDesc[1] != DetDesc[1] || MasksDesc[2] <= 0 || MasksDesc[3] <= 0)
	{
		UE_LOGF(LogComposite, Warning,
			"CompositePassSegmentation: Output descriptor mismatch. Expected fixed dets [1,N,4], labels [1,N,C], masks [1,N,H,W] with positive dimensions and matching N; got dets [%d,%d,%d], labels [%d,%d,%d], masks [%d,%d,%d,%d].",
			DetDesc[0], DetDesc[1], DetDesc[2],
			LabelsDesc[0], LabelsDesc[1], LabelsDesc[2],
			MasksDesc[0], MasksDesc[1], MasksDesc[2], MasksDesc[3]);
		bModelCreationFailed = true;
		return false;
	}

	const uint32 InNumQueries = static_cast<uint32>(DetDesc[1]);
	const uint32 InNumClasses = static_cast<uint32>(LabelsDesc[2]);
	const uint32 InMaskH = static_cast<uint32>(MasksDesc[2]);
	const uint32 InMaskW = static_cast<uint32>(MasksDesc[3]);

	// RDG buffer sizes are uint32 bytes. Validate each float tensor so a malformed or incompatible model
	// cannot wrap an allocation and let inference or the shaders access memory beyond it.
	uint64 InputElementCount = 0;
	uint64 DetsElementCount = 0;
	uint64 LabelsElementCount = 0;
	uint64 MasksElementCount = 0;
	if (!GetFloatBufferElementCount({ 3u, InModelHeight, InModelWidth }, InputElementCount)
		|| !GetFloatBufferElementCount({ InNumQueries, 4u }, DetsElementCount)
		|| !GetFloatBufferElementCount({ InNumQueries, InNumClasses }, LabelsElementCount)
		|| !GetFloatBufferElementCount({ InNumQueries, InMaskH, InMaskW }, MasksElementCount))
	{
		UE_LOGF(LogComposite, Warning,
			"CompositePassSegmentation: Model tensor exceeds the supported RDG buffer size of %llu float elements. "
			"Input [1,3,%u,%u], dets [1,%u,4], labels [1,%u,%u], masks [1,%u,%u,%u].",
			MaxFloatBufferElements, InModelHeight, InModelWidth, InNumQueries, InNumQueries, InNumClasses, InNumQueries, InMaskH, InMaskW);
		bModelCreationFailed = true;
		return false;
	}

	// The preprocess dispatch covers the model input and the filter dispatch covers the queries; both must stay
	// within the RHI's per-dimension thread-group limit.
	const FIntVector MaxGroups = GRHIMaxDispatchThreadGroupsPerDimension;
	if (FMath::DivideAndRoundUp(InModelWidth, FSegPreprocessCS::ThreadGroupSize) > static_cast<uint32>(MaxGroups.X)
		|| FMath::DivideAndRoundUp(InModelHeight, FSegPreprocessCS::ThreadGroupSize) > static_cast<uint32>(MaxGroups.Y)
		|| FMath::DivideAndRoundUp(InNumQueries, FSegFilterQueriesCS::ThreadGroupSize) > static_cast<uint32>(MaxGroups.X))
	{
		UE_LOGF(LogComposite, Warning,
			"CompositePassSegmentation: Model input %ux%u or %u queries exceed the compute dispatch limit of %dx%d thread groups.",
			InModelWidth, InModelHeight, InNumQueries, MaxGroups.X, MaxGroups.Y);
		bModelCreationFailed = true;
		return false;
	}

	// Cache all dimensions
	CachedModelWidth = InModelWidth;
	CachedModelHeight = InModelHeight;
	CachedNumQueries = InNumQueries;
	CachedNumClasses = InNumClasses;
	CachedMaskH = InMaskH;
	CachedMaskW = InMaskW;

	UE_LOGF(LogComposite, Log, "CompositePassSegmentation: Model loaded - Input %ux%u, %u queries, %u classes, mask %ux%u.",
		InModelWidth, InModelHeight, InNumQueries, InNumClasses, InMaskW, InMaskH);

	ModelState = MakeShared<UE::Composite::FSegmentationModelState, ESPMode::ThreadSafe>();
	ModelState->Instance = MoveTemp(Instance);
	return true;
}

FCompositeCorePassProxy* UCompositePassSegmentation::GetProxy(
	const UE::CompositeCore::FPassInputDecl& InputDecl,
	FCompositeTraversalContext& InContext,
	FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	using namespace UE::Composite;

	// Lazy model creation
	UpdateModelDataCache();
	if (!ModelState.IsValid())
	{
		if (!TryCreateModelInstance())
		{
			return nullptr;
		}
	}

	// Resolve the selected classes to model logit indices, dropping any out of range.
	TArray<uint32> ResolvedClassIndices = ResolveTargetClassIndices(true);
	if (ResolvedClassIndices.Num() == 0)
	{
		UE_LOGF(LogComposite, Warning, "CompositePassSegmentation: No valid target classes selected. Skipping.");
		return nullptr;
	}

	FCompositePassSegmentationProxy* Proxy = InFrameAllocator.Create<FCompositePassSegmentationProxy>(
		UE::CompositeCore::FPassInputDeclArray{ InputDecl });
	Proxy->ModelState = ModelState;
	Proxy->ConfidenceThreshold = SanitizeThreshold(RFDETRSettings.ConfidenceThreshold);
	Proxy->TargetClassIndices = MoveTemp(ResolvedClassIndices);
	Proxy->MaskThreshold = SanitizeThreshold(RFDETRSettings.MaskThreshold);
	Proxy->bInvertMask = bInvertMask;
	Proxy->bInputIsPremultiplied = bInputIsPremultiplied;
	Proxy->ModelWidth = CachedModelWidth;
	Proxy->ModelHeight = CachedModelHeight;
	Proxy->NumQueries = CachedNumQueries;
	Proxy->NumClasses = CachedNumClasses;
	Proxy->MaskH = CachedMaskH;
	Proxy->MaskW = CachedMaskW;

	return Proxy;
}

#if WITH_EDITOR
void UCompositePassSegmentation::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetMemberPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UCompositePassSegmentation, ModelData))
	{
		// Invalidate cached model — next GetProxy() will recreate
		ResetModelInstance();
	}
}
#endif
