// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassResample.h"

#include "Containers/Array.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "CoreTypes.h"
#include "GlobalShader.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/AssertionMacros.h"
#include "PixelShaderUtils.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RHI.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneRenderingAllocator.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "ShaderCompilerCore.h"
#include "ShaderPermutation.h"
#include "Templates/UnrealTemplate.h"
#include "UnrealClient.h"

DECLARE_GPU_STAT_NAMED(FCompositeResample, TEXT("Composite.Resample"));

class FCompositePassResampleShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositePassResampleShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositePassResampleShader, FGlobalShader);

	// One permutation per ECompositeResamplingFilter, indexed by its raw value (pinned by static_assert).
	class FFilterDim : SHADER_PERMUTATION_INT("RESAMPLE_FILTER", static_cast<int32>(ECompositeResamplingFilter::Count));
	using FPermutationDomain = TShaderPermutationDomain<FFilterDim>;

	static_assert(static_cast<int32>(ECompositeResamplingFilter::Count) == 6,
		"Update CompositeResample.usf when adding a resampling filter");

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER(FScreenTransform, SvPositionToInputTextureUV)
		SHADER_PARAMETER(FVector2f, Dir)
		SHADER_PARAMETER(float, FilterScale)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		SHADER_PARAMETER(uint32, bInvertedAlpha)
		SHADER_PARAMETER(uint32, bLastPass)
		SHADER_PARAMETER(uint32, ReadEncoding)
		SHADER_PARAMETER(uint32, WriteEncoding)
		SHADER_PARAMETER(uint32, bClampToHalf)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		// The shared sRGB helpers use half types, which cannot represent decoded HDR highlights.
		OutEnvironment.FullPrecisionInPS = true;
	}
};
IMPLEMENT_GLOBAL_SHADER(FCompositePassResampleShader, "/Plugin/Composite/Private/CompositeResample.usf", "MainPS", SF_Pixel);

namespace UE::Composite::Private
{
	using namespace CompositeCore;

	/** One planned single-axis resample: down or up, horizontal or vertical. */
	struct FResampleStep
	{
		/** Image size after this step runs. */
		FIntPoint Size = FIntPoint::ZeroValue;

		/** Filter to resample with -- the downsample filter on the way down, the upsample filter back up. */
		ECompositeResamplingFilter Filter = ECompositeResamplingFilter::Box;

		/** Axis this step resamples. */
		bool bVertical = false;
	};

	/** Inline capacity for ordinary reductions; extreme reductions can require additional stages. */
	static constexpr int32 MaxResampleSteps = 4;
	static constexpr int32 MaxReductionPerStep = 8;

	static FRHISamplerState* GetFilterSamplerState(ECompositeResamplingFilter Filter, float FilterScale, bool bDecodeOnRead)
	{
		// Hardware bilinear is valid only for magnification without decoding.
		// Keep this condition synchronized with CompositeResample.usf.
		const bool bUseHardwareBilinear = (Filter == ECompositeResamplingFilter::Bilinear) && (FilterScale <= 1.0f) && !bDecodeOnRead;

		return bUseHardwareBilinear
			? TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI()
			: TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	}

	/** Allocates a graph-local float intermediate, retaining signed filter lobes. */
	[[nodiscard]] static FScreenPassRenderTarget CreateResampleIntermediate(
		FRDGBuilder& GraphBuilder,
		const FIntPoint& Size,
		EPixelFormat Format,
		const TCHAR* Name)
	{
		const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(
			Size,
			Format,
			FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_RenderTargetable);

		return FScreenPassRenderTarget(
			GraphBuilder.CreateTexture(Desc, Name),
			FIntRect(FIntPoint::ZeroValue, Size),
			ERenderTargetLoadAction::ENoAction);
	}

	/** Adds one resample pass, filtering along a single axis. */
	static void AddResampleAxisPass(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const FScreenPassTexture& Input,
		const FScreenPassRenderTarget& Output,
		ECompositeResamplingFilter Filter,
		bool bVertical,
		bool bInvertedAlpha,
		bool bLastPass,
		EEncoding ReadEncoding,
		EEncoding WriteEncoding,
		bool bDecodedInput)
	{
		if (static_cast<uint8>(Filter) >= static_cast<uint8>(ECompositeResamplingFilter::Count))
		{
			Filter = ECompositeResamplingFilter::Bilinear;
		}
		const FIntPoint InputSize = Input.ViewRect.Size();
		const FIntPoint OutputSize = Output.ViewRect.Size();
		const int32 InputExtentOnAxis = bVertical ? InputSize.Y : InputSize.X;
		const int32 OutputExtentOnAxis = bVertical ? OutputSize.Y : OutputSize.X;

		FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());

		FCompositePassResampleShader::FPermutationDomain PermutationVector;
		const int32 FilterIndex = static_cast<int32>(Filter);
		PermutationVector.Set<FCompositePassResampleShader::FFilterDim>(
			FilterIndex < static_cast<int32>(ECompositeResamplingFilter::Count)
			? FilterIndex : static_cast<int32>(ECompositeResamplingFilter::Bilinear));

		const float FilterScale = static_cast<float>(InputExtentOnAxis) / static_cast<float>(FMath::Max(OutputExtentOnAxis, 1));

		FCompositePassResampleShader::FParameters* Parameters = GraphBuilder.AllocParameters<FCompositePassResampleShader::FParameters>();
		Parameters->Input = GetScreenPassTextureInput(Input, GetFilterSamplerState(Filter, FilterScale, ReadEncoding != EEncoding::Linear));
		Parameters->SvPositionToInputTextureUV = (
			FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Output), FScreenTransform::ETextureBasis::TexelPosition, FScreenTransform::ETextureBasis::ViewportUV) *
			FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Input), FScreenTransform::ETextureBasis::ViewportUV, FScreenTransform::ETextureBasis::TextureUV));
		Parameters->Dir = bVertical ? FVector2f(0.0f, 1.0f) : FVector2f(1.0f, 0.0f);
		Parameters->FilterScale = FilterScale;
		const float Gamma = InView.Family->RenderTarget->GetDisplayGamma();
		Parameters->DisplayGamma = FVector2f(Gamma, 1.0f / Gamma);
		Parameters->bInvertedAlpha = bInvertedAlpha ? 1u : 0u;
		Parameters->bLastPass = bLastPass ? 1u : 0u;
		Parameters->ReadEncoding = static_cast<uint32>(ReadEncoding);
		Parameters->WriteEncoding = static_cast<uint32>(WriteEncoding);
		// Decoded values, including filter overshoot, can exceed the FP16 range of a linear intermediate.
		Parameters->bClampToHalf = bDecodedInput && WriteEncoding == EEncoding::Linear
			&& Output.Texture->Desc.Format == PF_FloatRGBA;
		Parameters->RenderTargets[0] = Output.GetRenderTargetBinding();

		TShaderMapRef<FCompositePassResampleShader> PixelShader(GlobalShaderMap, PermutationVector);
		FPixelShaderUtils::AddFullscreenPass(
			GraphBuilder,
			GlobalShaderMap,
			RDG_EVENT_NAME("Composite.Resample.%s (%dx%d)", bVertical ? TEXT("Vertical") : TEXT("Horizontal"), OutputSize.X, OutputSize.Y),
			PixelShader,
			Parameters,
			Output.ViewRect
		);
	}

	int32 FCompositePassResampleProxy::GetNextAxisSize(int32 InputExtent, int32 TargetExtent, ECompositeResamplingFilter Filter)
	{
		check(InputExtent > 0 && TargetExtent > 0);

		if (Filter == ECompositeResamplingFilter::Box)
		{
			// Smallest target multiple that keeps this reduction within the tap budget.
			// Every intermediate grid aligns with the final target-bin boundaries, preserving
			// the area average even when consecutive intermediate ratios are fractional.
			const int64 Multiple = FMath::DivideAndRoundUp(
				static_cast<int64>(InputExtent), static_cast<int64>(TargetExtent) * MaxReductionPerStep);
			return static_cast<int32>(Multiple * TargetExtent);
		}

		// Use target multiples of powers of MaxReductionPerStep to keep each
		// reconstruction-filter stage within the tap budget. Changing this cascade
		// changes the combined frequency response. Point samples directly at any ratio.
		int32 Next = TargetExtent;
		if (Filter != ECompositeResamplingFilter::Point)
		{
			while (static_cast<int64>(Next) * MaxReductionPerStep < InputExtent)
			{
				Next *= MaxReductionPerStep;
			}
		}
		return Next;
	}

	FIntPoint FCompositePassResampleProxy::ResolveTargetSize(const FIntPoint& OutputSize, const FIntPoint& InputSize) const
	{
		// Validate before converting to integers. Property metadata does not constrain values arriving
		// from Blueprint, Sequencer or a direct proxy, and a huge/NaN float must never reach RoundToInt.
		double Width;
		double Height;

		if (Mode == ECompositePassResampleMode::Scale)
		{
			const double Percent = FMath::IsFinite(ScalePercent)
				? FMath::Clamp(ScalePercent, UCompositePassResample::MinScalePercent, UCompositePassResample::MaxScalePercent)
				: 100.0;
			Width = FMath::Max(OutputSize.X, 1) * (Percent / 100.0);
			Height = FMath::Max(OutputSize.Y, 1) * (Percent / 100.0);
		}
		else
		{
			Width = FMath::Max(TargetResolution.X, 1);
			Height = FMath::Max(TargetResolution.Y, 1);

			if (bMatchAspectRatio && OutputSize.X > 0 && OutputSize.Y > 0)
			{
				// Derive height from width so both axes end up with the same sample density.
				Height = Width * static_cast<double>(OutputSize.Y) / OutputSize.X;
			}
		}

		Width = FMath::Max(Width, 1.0);
		Height = FMath::Max(Height, 1.0);

		// Targets above both endpoints add no detail. Clamp proportionally when the aspect is locked.
		if (InputSize.X > 0 && InputSize.Y > 0 && OutputSize.X > 0 && OutputSize.Y > 0)
		{
			const double MaxWidth = FMath::Max(InputSize.X, OutputSize.X);
			const double MaxHeight = FMath::Max(InputSize.Y, OutputSize.Y);
			if (Mode == ECompositePassResampleMode::Scale || bMatchAspectRatio)
			{
				// Keep the output's sample density equal on both axes when an endpoint limits one.
				const double EndpointScale = FMath::Min(1.0, FMath::Min(MaxWidth / Width, MaxHeight / Height));
				Width *= EndpointScale;
				Height *= EndpointScale;
			}
			else
			{
				Width = FMath::Min(Width, MaxWidth);
				Height = FMath::Min(Height, MaxHeight);
			}
		}

		// An identity allocates no intermediate, so it may exceed the target budget.
		// Check rounding intervals before converting potentially large values to integers.
		if (InputSize == OutputSize && OutputSize.X > 0 && OutputSize.Y > 0
			&& Width >= OutputSize.X - 0.5 && Width < OutputSize.X + 0.5
			&& Height >= OutputSize.Y - 0.5 && Height < OutputSize.Y + 0.5)
		{
			return OutputSize;
		}

		const int32 MaxDimension = FMath::Max(static_cast<int32>(GetMax2DTextureDimension()), 1);
		const double DimensionScale = FMath::Min(1.0, static_cast<double>(MaxDimension) / FMath::Max(Width, Height));
		const double BudgetScale = FMath::Min(1.0, FMath::Sqrt(static_cast<double>(UCompositePassResample::MaxTargetPixels) / (Width * Height)));
		const double LimitScale = FMath::Min(DimensionScale, BudgetScale);
		// Floor a limited request so rounding cannot take it back over the area budget.
		const auto ToDimension = [LimitScale, MaxDimension](double Value)
		{
			const int32 Rounded = LimitScale < 1.0 ? FMath::FloorToInt32(Value * LimitScale) : FMath::RoundToInt32(Value);
			return FMath::Clamp(Rounded, UCompositePassResample::MinTargetResolution, MaxDimension);
		};
		return FIntPoint(
			ToDimension(Width), ToDimension(Height));
	}

	FPassTexture FCompositePassResampleProxy::Add(
		FRDGBuilder& GraphBuilder,
		const FSceneView& InView,
		const FPassInputArray& Inputs,
		const FPassContext& PassContext) const
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeResample, "Composite.Resample");

		check(ValidateInputs(Inputs));

		const UE::CompositeCore::FResourceMetadata& Metadata = Inputs[0].Metadata;
		const FScreenPassTexture& InputTexture = Inputs[0].Texture;

		const FIntPoint InputSize = InputTexture.ViewRect.Size();
		const FIntPoint OutputSize = PassContext.OutputViewRect.Size();
		const FIntPoint TargetSize = ResolveTargetSize(OutputSize, InputSize);

		// Empty input cannot be sampled, but a supplied final target must still be initialized.
		const bool bOutputHasArea = OutputSize.X > 0 && OutputSize.Y > 0;
		if (!bOutputHasArea || InputSize.X <= 0 || InputSize.Y <= 0)
		{
			if (bOutputHasArea && Inputs.OverrideOutput.IsValid())
			{
				FScreenPassRenderTarget Output = Inputs.OverrideOutput;
				const FLinearColor ClearColor(0.0f, 0.0f, 0.0f, Metadata.bInvertedAlpha ? 1.0f : 0.0f);
				AddClearRenderTargetPass(GraphBuilder, Output.Texture, ClearColor, Output.ViewRect);
				return UE::CompositeCore::FPassTexture{ MoveTemp(Output), Metadata };
			}
			return Inputs[0];
		}

		// Matching extents need no filtering; an override still requires a copy to the final target.
		if (TargetSize == OutputSize && InputSize == OutputSize)
		{
			if (Inputs.OverrideOutput.IsValid())
			{
				FScreenPassRenderTarget PassThrough = Inputs.OverrideOutput;
				AddDrawTexturePass(GraphBuilder, InView, InputTexture, PassThrough);

				return UE::CompositeCore::FPassTexture{ MoveTemp(PassThrough), Metadata };
			}

			return Inputs[0];
		}

		const EPixelFormat InputFormat = InputTexture.Texture->Desc.Format;
		const bool bInputFullPrecision = InputFormat == PF_A32B32G32R32F;
		FScreenPassRenderTarget Output = Inputs.OverrideOutput;

		// If the override output is provided, it means that this is the last pass in post processing.
		if (!Output.IsValid())
		{
			const EPixelFormat OutputFormat = bInputFullPrecision ? InputFormat : PF_Unknown;
			Output = CreateOutputRenderTarget(GraphBuilder, InView, PassContext.OutputViewRect,
				InputTexture.Texture->Desc, TEXT("CompositeResampleOutput"), OutputFormat);
		}

		// Plan separable passes up front so the final active axis can write directly to Output.
		// Skip unchanged axes: approximating filters would soften them even at unit scale.
		TArray<FResampleStep, TInlineAllocator<MaxResampleSteps>> Steps;
		FIntPoint Running = InputSize;
		const auto AppendAxis = [&Steps, &Running](int32 Goal, ECompositeResamplingFilter Filter, bool bVertical)
		{
			int32& Extent = bVertical ? Running.Y : Running.X;
			while (Extent != Goal)
			{
				Extent = GetNextAxisSize(Extent, Goal, Filter);
				Steps.Add(FResampleStep{ Running, Filter, bVertical });
			}
		};
		const auto AppendLeg = [&Running, &AppendAxis](FIntPoint Goal, ECompositeResamplingFilter Filter)
		{
			// Shrink before growing in a mixed-axis resize; otherwise a narrow/tall source and a
			// wide/short target can allocate an intermediate much larger than either endpoint.
			const bool bVerticalFirst = static_cast<int64>(Running.X) * Goal.Y < static_cast<int64>(Goal.X) * Running.Y;
			AppendAxis(bVerticalFirst ? Goal.Y : Goal.X, Filter, bVerticalFirst);
			AppendAxis(bVerticalFirst ? Goal.X : Goal.Y, Filter, !bVerticalFirst);
		};
		AppendLeg(TargetSize, DownsampleFilter);
		AppendLeg(OutputSize, UpsampleFilter);

		// An empty plan means input, target and output all already agree, which the early-out above
		// consumed. The last step always lands on the output size, which is what lets it own Output.
		check(!Steps.IsEmpty());
		check(Steps.Last().Size == OutputSize);

		// Decode once at the first step and encode once at the last; intermediates stay linear.
		const EEncoding BracketEncoding = bFilterInLinearSpace ? Metadata.Encoding : EEncoding::Linear;

		const bool bDecodeInput = BracketEncoding == EEncoding::Gamma || BracketEncoding == EEncoding::sRGB;
		const EPixelFormat IntermediateFormat = GetIntermediateFormat(InputFormat);
		FScreenPassTexture Current = InputTexture;
		for (int32 StepIndex = 0; StepIndex < Steps.Num(); ++StepIndex)
		{
			const FResampleStep& Step = Steps[StepIndex];
			const bool bIsLastStep = (StepIndex == Steps.Num() - 1);

			const FScreenPassRenderTarget StepOutput = bIsLastStep
				? Output
				: CreateResampleIntermediate(
					GraphBuilder,
					Step.Size,
					IntermediateFormat,
					TEXT("CompositeResampleIntermediate"));

			const EEncoding ReadEncoding = (StepIndex == 0) ? BracketEncoding : EEncoding::Linear;
			const EEncoding WriteEncoding = bIsLastStep ? BracketEncoding : EEncoding::Linear;

			AddResampleAxisPass(GraphBuilder, InView, Current, StepOutput, Step.Filter, Step.bVertical, Metadata.bInvertedAlpha, bIsLastStep, ReadEncoding, WriteEncoding, bDecodeInput);
			Current = StepOutput;
		}

		return UE::CompositeCore::FPassTexture{ MoveTemp(Output), Metadata };
	}
}

UCompositePassResample::UCompositePassResample(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, Mode(ECompositePassResampleMode::Resolution)
	, TargetResolution(1920, 1080)
	, ScalePercent(33.0f)
	, DownsampleFilter(ECompositeResamplingFilter::Bilinear)
	, UpsampleFilter(ECompositeResamplingFilter::Bilinear)
	, bMatchAspectRatio(false)
	, bFilterInLinearSpace(true)
{
}

UCompositePassResample::~UCompositePassResample() = default;

bool UCompositePassResample::GetIsActive() const
{
	if (!Super::GetIsActive())
	{
		return false;
	}

	if (Mode == ECompositePassResampleMode::Scale)
	{
		// Input dimensions are unknown here. Even Scale 100 can require a real reduction;
		// the proxy skips the draw only when input, target and output dimensions all match.
		return true;
	}

	return TargetResolution.X >= MinTargetResolution && (bMatchAspectRatio || TargetResolution.Y >= MinTargetResolution);
}

FCompositeCorePassProxy* UCompositePassResample::GetProxy(
	const UE::CompositeCore::FPassInputDecl& InputDecl,
	FCompositeTraversalContext& InContext,
	FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	using namespace UE::Composite::Private;

	FCompositePassResampleProxy* Proxy = InFrameAllocator.Create<FCompositePassResampleProxy>(UE::CompositeCore::FPassInputDeclArray{ InputDecl });
	Proxy->Mode = Mode;
	Proxy->TargetResolution = TargetResolution;
	Proxy->ScalePercent = ScalePercent;
	Proxy->DownsampleFilter = DownsampleFilter;
	Proxy->UpsampleFilter = UpsampleFilter;
	Proxy->bMatchAspectRatio = bMatchAspectRatio;
	Proxy->bFilterInLinearSpace = bFilterInLinearSpace;

	return Proxy;
}

