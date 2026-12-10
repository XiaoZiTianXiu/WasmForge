// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassChromaticAberration.h"
#include "PixelShaderUtils.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "UnrealClient.h"

DECLARE_GPU_STAT_NAMED(FCompositeChromaticAberration, TEXT("Composite.ChromaticAberration"));

class FCompositeChromaticAberrationShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositeChromaticAberrationShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositeChromaticAberrationShader, FGlobalShader);
	class FDebugDim : SHADER_PERMUTATION_BOOL("CHROMATIC_DEBUG");
	class FDitherDim : SHADER_PERMUTATION_BOOL("CHROMATIC_DITHER");
	using FPermutationDomain = TShaderPermutationDomain<FDebugDim, FDitherDim>;
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER_STRUCT(FScreenPassTextureViewportParameters, Output)
		SHADER_PARAMETER_ARRAY(FVector4f, Spectrum, [64])
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, SpectralLUT)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, SpreadLUT)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float>, MaterialCurveLUT)
		SHADER_PARAMETER(uint32, DitherFrame)
		SHADER_PARAMETER(FVector2f, Center)
		SHADER_PARAMETER(float, ReferenceRadius)
		SHADER_PARAMETER(float, CenterFalloff)
		SHADER_PARAMETER(FVector2f, MaterialCurveRange)
		SHADER_PARAMETER(uint32, bCustomCurve)
		SHADER_PARAMETER(float, SpreadExtent)
		SHADER_PARAMETER(uint32, SpreadClippedSides)
		SHADER_PARAMETER(uint32, bShowSpreadGraph)
		SHADER_PARAMETER(float, OverlayOpacity)
		SHADER_PARAMETER(int32, NumSamples)
		SHADER_PARAMETER(uint32, bIdentity)
		SHADER_PARAMETER(uint32, bInvertedAlpha)
		SHADER_PARAMETER(uint32, SourceEncoding)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCompositeChromaticAberrationShader, "/Plugin/Composite/Private/CompositeChromaticAberration.usf", "MainPS", SF_Pixel);

// Decode stored RGB once, at native resolution, before any resampling.
class FCompositeChromaticDecodeShader : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCompositeChromaticDecodeShader);
	SHADER_USE_PARAMETER_STRUCT(FCompositeChromaticDecodeShader, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, Input)
		SHADER_PARAMETER_STRUCT(FScreenPassTextureViewportParameters, Output)
		SHADER_PARAMETER(uint32, SourceEncoding)
		SHADER_PARAMETER(FVector2f, DisplayGamma)
		SHADER_PARAMETER(uint32, bClampToHalf)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCompositeChromaticDecodeShader, "/Plugin/Composite/Private/CompositeChromaticAberration.usf", "DecodePS", SF_Pixel);

namespace UE::Composite::Private
{
	namespace Chromatic
	{
		static float FiniteClamp(float Value, float Min, float Max, float Default)
		{
			return FMath::IsFinite(Value) ? FMath::Clamp(Value, Min, Max) : Default;
		}
	}
	double FCompositePassChromaticAberrationProxy::RefractiveIndex(double WavelengthNm)
	{
		// SCHOTT N-BK7 Sellmeier coefficients, with wavelength in micrometers.
		// https://www.schott.com/shop/advanced-optics/en/Optical-Glass/N-BK7/c/glass-N-BK7
		constexpr double B[3] = { 1.03961212, 0.231792344, 1.01046945 };
		constexpr double C[3] = { 0.00600069867, 0.0200179144, 103.560653 };
		const double Nm = FMath::IsFinite(WavelengthNm) ? FMath::Clamp(WavelengthNm, 380.0, 780.0) : 587.56;
		const double L2 = FMath::Square(Nm * 0.001);
		double N2 = 1.0;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			N2 += B[Index] * L2 / (L2 - C[Index]);
		}
		return FMath::Sqrt(N2);
	}

	FCompositeChromaticSpectrum FCompositePassChromaticAberrationProxy::BuildSpectrum() const
	{
		FCompositeChromaticSpectrum Result;
		Result.NumSamples = Quality == ECompositeChromaticQuality::Low ? 8 : Quality == ECompositeChromaticQuality::High ? FCompositeChromaticSpectrum::MaxSamples : 16;
		const float Strength = Chromatic::FiniteClamp(Amount, -100.0f, 100.0f, 0.0f);
		const FVector3f Shifts(Chromatic::FiniteClamp(CustomShift.X, -4, 4, 0), Chromatic::FiniteClamp(CustomShift.Y, -4, 4, 0), Chromatic::FiniteClamp(CustomShift.Z, -4, 4, 0));
		// A C1, shape-preserving curve through the B/G/R controls at 460/545/610nm.
		// Continue the end slopes into the spectral tails: clamping at the controls
		// previously collapsed broad response bands to a single sharp image offset.
		const float BlueSecant = (Shifts.Y - Shifts.Z) / 85.0f;
		const float RedSecant = (Shifts.X - Shifts.Y) / 65.0f;
		const float GreenSlope = BlueSecant * RedSecant > 0
			? 2.0f * BlueSecant * RedSecant / (BlueSecant + RedSecant) : 0.0f;
		// Limit end tangents before interpolation so the complete 380-780nm curve
		// stays within [-4,4] without clipping the evaluated curve into plateaus.
		const float BlueSlope = FMath::Clamp(BlueSecant, (Shifts.Z - 4.0f) / 80.0f, (Shifts.Z + 4.0f) / 80.0f);
		const float RedSlope = FMath::Clamp(RedSecant, (-4.0f - Shifts.X) / 170.0f, (4.0f - Shifts.X) / 170.0f);
		const auto EvaluateCustom = [&](float Nm)
		{
			if (Nm <= 460.0f) { return Shifts.Z + (Nm - 460.0f) * BlueSlope; }
			if (Nm >= 610.0f) { return Shifts.X + (Nm - 610.0f) * RedSlope; }
			return Nm < 545.0f
				? FMath::CubicInterp(Shifts.Z, BlueSlope * 85.0f, Shifts.Y, GreenSlope * 85.0f, (Nm - 460.0f) / 85.0f)
				: FMath::CubicInterp(Shifts.Y, GreenSlope * 65.0f, Shifts.X, RedSlope * 65.0f, (Nm - 545.0f) / 65.0f);
		};
		const double Nd = RefractiveIndex(587.56);
		// Reference optical-power dispersion. Amount=1 gives N-BK7 ~1px F/C separation at the
		// corner of a 1920px-wide image. No claim of a complete multi-element lens model.
		static const double CrownDispersion = (RefractiveIndex(486.13) - RefractiveIndex(656.27)) / (RefractiveIndex(587.56) - 1.0);
		const auto Evaluate = [&](float Nm)
		{
			// Broad, positive approximate RGB response bands; not a measured sensor or a
			// reconstruction of the original spectrum from RGB. Normalize discrete weights below.
			const FVector3f W(FMath::Exp(-0.5f * FMath::Square((Nm - 610.0f) / 45.0f)), FMath::Exp(-0.5f * FMath::Square((Nm - 545.0f) / 35.0f)), FMath::Exp(-0.5f * FMath::Square((Nm - 460.0f) / 30.0f)));
			float Offset;
			if (bCustomColorShifts)
			{
				Offset = EvaluateCustom(Nm);
			}
			else { Offset = static_cast<float>((RefractiveIndex(Nm) - Nd) / (Nd - 1.0) / CrownDispersion); }
			return FVector4f(W, Offset * Strength);
		};
		FVector3f Total(0, 0, 0);
		for (int32 I = 0; I < Result.NumSamples; ++I)
		{
			const FVector4f S = Evaluate(380.0f + 400.0f * (I + 0.5f) / Result.NumSamples);
			const FVector3f W(S.X, S.Y, S.Z);
			Result.Samples[I] = S;
			Total += W;
			Result.MaxDisplacement = FMath::Max(Result.MaxDisplacement, FMath::Abs(S.W));
			Result.bIdentity &= S.W == 0.0f;
		}
		if (bTemporalDither || bDebugOverlay)
		{
			// A 3.125nm grid avoids per-pixel Sellmeier/exp evaluation and includes both
			// endpoints. Do not interpolate the coarse midpoint table: it cannot reach
			// the first/last half-bin and makes Low quality change the dispersion profile.
			for (int32 I = 0; I < FCompositeChromaticSpectrum::LUTSize; ++I)
			{
				Result.LUT[I] = Evaluate(380.0f + 400.0f * I / (FCompositeChromaticSpectrum::LUTSize - 1));
				Result.MaxDisplacement = FMath::Max(Result.MaxDisplacement, FMath::Abs(Result.LUT[I].W));
				Result.bIdentity &= Result.LUT[I].W == 0.0f;
			}
		}
		for (int32 I = 0; I < Result.NumSamples; ++I)
		{
			FVector4f& S = Result.Samples[I];
			S.X /= Total.X; S.Y /= Total.Y; S.Z /= Total.Z;
		}
		Result.MaxDisplacement = FMath::CeilToFloat(Result.MaxDisplacement);
		if (bDebugOverlay)
		{
			FVector3f ResponseTotal(0, 0, 0);
			for (const FVector4f& S : Result.LUT) { ResponseTotal += FVector3f(S.X, S.Y, S.Z); }
			float CurveMin = MAX_flt, CurveMax = -MAX_flt;
			for (int32 I = 0; I < FCompositeChromaticSpectrum::LUTSize; ++I)
			{
				const float Nm = 380.0f + 400.0f * I / (FCompositeChromaticSpectrum::LUTSize - 1);
				// Plot the same material equation used for displacement, before Amount.
				// Approximate RGB response weights are not published material measurements.
				const float Value = bCustomColorShifts ? EvaluateCustom(Nm) : static_cast<float>(RefractiveIndex(Nm));
				Result.MaterialCurve[I] = Value;
				CurveMin = FMath::Min(CurveMin, Value); CurveMax = FMath::Max(CurveMax, Value);
			}
			// Fit only to the material: never rescale the top panel with Amount.
			const float CurveStep = bCustomColorShifts ? 0.5f : 0.001f;
			Result.MaterialCurveRange = FVector2f(FMath::FloorToFloat(CurveMin / CurveStep) * CurveStep, FMath::CeilToFloat(CurveMax / CurveStep) * CurveStep);
			if (Result.MaterialCurveRange.Y - Result.MaterialCurveRange.X < CurveStep * 0.5f)
			{
				Result.MaterialCurveRange.X -= CurveStep; Result.MaterialCurveRange.Y += CurveStep;
			}
			// Keep displacement linear on screen as Amount changes. Only explicit preview
			// zoom changes the axis; effect bounds still use MaxDisplacement independently.
			Result.SpreadExtent = static_cast<float>(FMath::Clamp(PreviewRange, 1, 1000));
			for (const FVector4f& S : Result.LUT)
			{
				if (S.W < -Result.SpreadExtent) { Result.SpreadClippedSides |= 1u; }
				if (S.W > Result.SpreadExtent) { Result.SpreadClippedSides |= 2u; }
			}
			// Histogram the continuous wavelength response into radial displacement.
			// A white source line at the reference corner moves by S.W pixels. This is
			// an illustrative normalized distribution, not a simulation of TSR history.
			FVector4f Bins[FCompositeChromaticSpectrum::SpreadSize];
			for (FVector4f& Bin : Bins) { Bin = FVector4f(0, 0, 0, 0); }
			for (int32 I = 0; I < 512; ++I)
			{
				const float Position = (I + 0.5f) * (FCompositeChromaticSpectrum::LUTSize - 1) / 512.0f;
				const int32 L = FMath::FloorToInt(Position);
				const FVector4f S = FMath::Lerp(Result.LUT[L], Result.LUT[L + 1], Position - L);
				// Offscreen energy must not collapse into a false bright edge spike.
				if (FMath::Abs(S.W) > Result.SpreadExtent) { continue; }
				const float Bin = FMath::Clamp((0.5f + 0.5f * S.W / Result.SpreadExtent) * (FCompositeChromaticSpectrum::SpreadSize - 1), 0.0f, float(FCompositeChromaticSpectrum::SpreadSize - 1));
				const int32 B = FMath::FloorToInt(Bin);
				const FVector4f W(S.X / ResponseTotal.X, S.Y / ResponseTotal.Y, S.Z / ResponseTotal.Z, 0);
				Bins[B] += W * (1 - (Bin - B));
				Bins[FMath::Min(B + 1, FCompositeChromaticSpectrum::SpreadSize - 1)] += W * (Bin - B);
			}
			float Peak = 1e-8f;
			for (int32 I = 0; I < FCompositeChromaticSpectrum::SpreadSize; ++I)
			{
				// Small display-space filter prevents histogram aliasing. It does not
				// blur the composited image or add spectral taps to the image shader.
				const int32 Kernel[5] = {1, 4, 6, 4, 1};
				for (int32 K = 0; K < 5; ++K)
				{
					const int32 Source = I + K - 2;
					if (Source >= 0 && Source < FCompositeChromaticSpectrum::SpreadSize)
					{
						Result.Spread[I] += Bins[Source] * (Kernel[K] / 16.0f);
					}
				}
				Peak = FMath::Max(Peak, FMath::Max3(Result.Spread[I].X, Result.Spread[I].Y, Result.Spread[I].Z));
			}
			for (FVector4f& S : Result.Spread) { S /= Peak; }
		}
		return Result;
	}

	FPassTexture FCompositePassChromaticAberrationProxy::Add(FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPassInputArray& Inputs, const FPassContext& PassContext) const
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, FCompositeChromaticAberration, "Composite.ChromaticAberration");
		check(ValidateInputs(Inputs));
		const auto& Metadata = Inputs[0].Metadata;
		const FScreenPassTexture& InputTexture = Inputs[0].Texture;
		const FCompositeChromaticSpectrum Data = BuildSpectrum();
		const float Opacity = Chromatic::FiniteClamp(OverlayOpacity, 0, 1, 0.85f);
		const bool bShowGraph = bDebugOverlay && Opacity > 0;
		FScreenPassRenderTarget OutputTexture = Inputs.OverrideOutput;
		if (Data.bIdentity && !bShowGraph)
		{
			if (!OutputTexture.IsValid()) { return Inputs[0]; }
			AddDrawTexturePass(GraphBuilder, InView, InputTexture, OutputTexture);
			return FPassTexture{ MoveTemp(OutputTexture), Metadata };
		}
		if (!OutputTexture.IsValid())
		{
			// Do not narrow an FP32 input to scene color.
			const EPixelFormat InputFormat = InputTexture.Texture->Desc.Format;
			const EPixelFormat OutputFormat = InputFormat == PF_A32B32G32R32F ? InputFormat : PF_Unknown;
			OutputTexture = CreateOutputRenderTarget(GraphBuilder, InView, PassContext.OutputViewRect,
				InputTexture.Texture->Desc, TEXT("CompositeChromaticAberrationOutput"), OutputFormat);
		}
		const bool bEncoded = Metadata.Encoding != EEncoding::Linear;
		const float Gamma = InView.Family->RenderTarget->GetDisplayGamma();
		const FVector2f DisplayGamma(Gamma, 1.0f / Gamma);

		FScreenPassTexture LinearInput = InputTexture;
		if (bEncoded)
		{
			const FIntRect Rect(FIntPoint::ZeroValue, InputTexture.ViewRect.Size());
			const auto Desc = FRDGTextureDesc::Create2D(Rect.Size(), GetIntermediateFormat(InputTexture.Texture->Desc.Format), FClearValueBinding::Black,
				TexCreate_ShaderResource | TexCreate_RenderTargetable);
			const FScreenPassRenderTarget Decoded(GraphBuilder.CreateTexture(Desc, TEXT("CompositeChromatic.LinearInput")), Rect, ERenderTargetLoadAction::ENoAction);
			auto* DecodeParameters = GraphBuilder.AllocParameters<FCompositeChromaticDecodeShader::FParameters>();
			DecodeParameters->Input = GetScreenPassTextureInput(InputTexture, TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI());
			DecodeParameters->Output = GetScreenPassTextureViewportParameters(FScreenPassTextureViewport(Decoded));
			DecodeParameters->SourceEncoding = static_cast<uint32>(Metadata.Encoding);
			DecodeParameters->DisplayGamma = DisplayGamma;
			DecodeParameters->bClampToHalf = Desc.Format == PF_FloatRGBA;
			DecodeParameters->RenderTargets[0] = Decoded.GetRenderTargetBinding();
			auto* ShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());
			TShaderMapRef<FCompositeChromaticDecodeShader> DecodeShader(ShaderMap);
			FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Composite.ChromaticAberration Decode"), DecodeShader, DecodeParameters, Rect);
			LinearInput = Decoded;
		}

		FCompositeChromaticAberrationShader::FPermutationDomain Permutation;
		Permutation.Set<FCompositeChromaticAberrationShader::FDebugDim>(bShowGraph);

		Permutation.Set<FCompositeChromaticAberrationShader::FDitherDim>(bTemporalDither);
		auto* P = GraphBuilder.AllocParameters<FCompositeChromaticAberrationShader::FParameters>();
		P->Input = GetScreenPassTextureInput(LinearInput, TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI());
		P->Output = GetScreenPassTextureViewportParameters(FScreenPassTextureViewport(OutputTexture));
		for (int32 I = 0; I < FCompositeChromaticSpectrum::MaxSamples; ++I) { P->Spectrum[I] = Data.Samples[I]; }
		static_assert(FCompositeChromaticSpectrum::LUTSize == 129, "Shader SpectralLUT size contract");
		static_assert(FCompositeChromaticSpectrum::MaxSamples == 64, "Shader Spectrum size contract");
		// Full-precision endpoints support stratified wavelength sampling.
		P->SpectralLUT = nullptr;
		if (bTemporalDither)
		{
			P->SpectralLUT = GraphBuilder.CreateSRV(CreateStructuredBuffer(GraphBuilder,
				TEXT("CompositeChromatic.SpectralLUT"), sizeof(FVector4f),
				FCompositeChromaticSpectrum::LUTSize, Data.LUT, sizeof(Data.LUT)));
		}
		P->SpreadLUT = nullptr;
		P->MaterialCurveLUT = nullptr;
		if (bShowGraph)
		{
			P->SpreadLUT = GraphBuilder.CreateSRV(CreateStructuredBuffer(GraphBuilder,
				TEXT("CompositeChromatic.SpreadLUT"), sizeof(FVector4f),
				FCompositeChromaticSpectrum::SpreadSize, Data.Spread, sizeof(Data.Spread)));
			P->MaterialCurveLUT = GraphBuilder.CreateSRV(CreateStructuredBuffer(GraphBuilder,
				TEXT("CompositeChromatic.MaterialCurveLUT"), sizeof(float),
				FCompositeChromaticSpectrum::LUTSize, Data.MaterialCurve, sizeof(Data.MaterialCurve)));
		}
		// Keep the complete integer counter for hashing, without a short TAA-cycle
		// repetition or a shared floating-point phase that slides across the image.
		P->DitherFrame = InView.Family && InView.Family->FrameNumber != MAX_uint32 ? InView.Family->FrameNumber : 0;
		// MRQ/MRG provide a deterministic index containing both temporal and spatial
		// samples. Prefer it so repeated renders do not depend on editor frame timing.
		if (InView.OverrideFrameIndexValue.IsSet()) { P->DitherFrame = InView.OverrideFrameIndexValue.GetValue(); }
		P->Center = FVector2f(Chromatic::FiniteClamp(Center.X, 0, 1, 0.5f), Chromatic::FiniteClamp(Center.Y, 0, 1, 0.5f));
		P->CenterFalloff = Chromatic::FiniteClamp(CenterFalloff, 0, 1, 0);
		// Half-diagonal in reference pixels. Width-based scaling keeps appearance stable
		// through resolution changes. Bounded Amount and CustomShift keep inverse scales positive.
		P->ReferenceRadius = 960.0f * FMath::Sqrt(1.0f + FMath::Square(static_cast<float>(InputTexture.ViewRect.Height()) / InputTexture.ViewRect.Width()));
		P->NumSamples = Data.NumSamples;
		P->bIdentity = Data.bIdentity;
		P->MaterialCurveRange = Data.MaterialCurveRange;
		P->bCustomCurve = bCustomColorShifts;
		P->SpreadExtent = Data.SpreadExtent;
		P->SpreadClippedSides = Data.SpreadClippedSides;
		P->bShowSpreadGraph = bDebugSpreadGraph;
		P->OverlayOpacity = Opacity;
		P->SourceEncoding = static_cast<uint32>(Metadata.Encoding);
		P->DisplayGamma = DisplayGamma;
		P->bInvertedAlpha = Metadata.bInvertedAlpha;
		P->RenderTargets[0] = OutputTexture.GetRenderTargetBinding();
		auto* ShaderMap = GetGlobalShaderMap(InView.GetShaderPlatform());
		TShaderMapRef<FCompositeChromaticAberrationShader> Shader(ShaderMap, Permutation);
		FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap, RDG_EVENT_NAME("Composite.ChromaticAberration %d samples (%dx%d)", Data.NumSamples, OutputTexture.ViewRect.Width(), OutputTexture.ViewRect.Height()), Shader, P, OutputTexture.ViewRect);
		return FPassTexture{ MoveTemp(OutputTexture), Metadata };
	}
}

UCompositePassChromaticAberration::UCompositePassChromaticAberration(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer) {}

bool UCompositePassChromaticAberration::GetIsActive() const
{
	const bool bGraph = bDebugOverlay && (!FMath::IsFinite(OverlayOpacity) || OverlayOpacity > 0);
	const bool bCustomNeutral = bCustomColorShifts && RedShift == 0 && GreenShift == 0 && BlueShift == 0;
	return Super::GetIsActive() && (bGraph || (FMath::IsFinite(Amount) && Amount != 0 && !bCustomNeutral));
}

FCompositeCorePassProxy* UCompositePassChromaticAberration::GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const
{
	using namespace UE::Composite::Private;
	auto* Proxy = InFrameAllocator.Create<FCompositePassChromaticAberrationProxy>(UE::CompositeCore::FPassInputDeclArray{ InputDecl });
	Proxy->Amount = Amount;
	Proxy->CenterFalloff = CenterFalloff;
	Proxy->bCustomColorShifts = bCustomColorShifts;
	Proxy->Quality = Quality;
	Proxy->CustomShift = FVector3f(RedShift, GreenShift, BlueShift);
	Proxy->Center = FVector2f(Center);
	Proxy->bDebugOverlay = bDebugOverlay;
	Proxy->bDebugSpreadGraph = bDebugSpreadGraph;
	Proxy->PreviewRange = PreviewRange;
	Proxy->bTemporalDither = bTemporalDither;
	Proxy->OverlayOpacity = OverlayOpacity;
	return Proxy;
}
