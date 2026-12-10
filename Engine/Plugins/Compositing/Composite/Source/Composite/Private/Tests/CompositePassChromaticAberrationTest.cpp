// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassChromaticAberration.h"
#include "Tests/CompositeTestHelpers.h"
#include "ColorManagement/TransferFunctions.h"
#include "RenderGraphUtils.h"
#include "RHIGPUReadback.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace UE::Composite::Tests
{
using namespace UE::CompositeCore;
using namespace UE::Composite::Private;

BEGIN_SHADER_PARAMETER_STRUCT(FChromaticUploadParameters, )
	RDG_TEXTURE_ACCESS(Texture, ERHIAccess::CopyDest)
END_SHADER_PARAMETER_STRUCT()

namespace Chromatic
{
struct FScenario
{
	FIntPoint Size = GTestViewSize;
	EEncoding Encoding = EEncoding::Linear;
	float Gamma = GTestDisplayGamma;
	bool bInvertedAlpha = false;
	uint32 Frame = 0;
	TOptional<uint32> FrameOverride;
};

static FLinearColor ConvertColor(FLinearColor Color, const FScenario& Scenario, bool bEncode)
{
	for (int32 Channel = 0; Channel < 3; ++Channel)
	{
		float& Value = Color.Component(Channel);
		if (Scenario.Encoding == EEncoding::Gamma)
		{
			Value = FMath::Pow(FMath::Max(Value, 0.0f), bEncode ? 1.0f / Scenario.Gamma : Scenario.Gamma);
		}
		else if (Scenario.Encoding == EEncoding::sRGB)
		{
			Value = bEncode ? UE::Color::EncodeSRGB(Value) : UE::Color::DecodeSRGB(Value);
		}
	}
	if (Scenario.bInvertedAlpha)
	{
		Color.A = 1.0f - Color.A;
	}
	return Color;
}

static TArray<FLinearColor> Render(
	const FCompositePassChromaticAberrationProxy& Proxy,
	TFunctionRef<FLinearColor(int32, int32)> Generator,
	const FScenario& Scenario = {})
{
	FCompositeTestView TestView(Scenario.Gamma);
	const_cast<FSceneViewFamily*>(TestView.Get()->Family)->FrameNumber = Scenario.Frame;
	TestView.Get()->OverrideFrameIndexValue = Scenario.FrameOverride;
	TArray<FLinearColor> Pixels;
	Pixels.SetNumUninitialized(Scenario.Size.X * Scenario.Size.Y);
	FRHIGPUTextureReadback Readback(TEXT("Chromatic.Download"));
	const FIntPoint OutputOffset(7, 2);
	DispatchAndWait(TestView.Get(), [&Proxy, Generator, &Scenario, &Readback, OutputOffset](FRDGBuilder& GraphBuilder, const FSceneView& View)
	{
		// Different padded view rectangles exercise viewport transforms as well as sampling.
		const FIntPoint InputOffset(3, 5);
		const FIntPoint InputExtent = Scenario.Size + InputOffset + FIntPoint(4, 7);
		const FIntRect InputRect(InputOffset, InputOffset + Scenario.Size);
		const FIntRect OutputRect(OutputOffset, OutputOffset + Scenario.Size);
		FRDGTextureRef Input = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(InputExtent, PF_A32B32G32R32F,FClearValueBinding::Black, ETextureCreateFlags::None), TEXT("Chromatic.Input"));
		FRDGTextureRef Output = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(OutputRect.Max, PF_A32B32G32R32F, FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable), TEXT("Chromatic.Output"));
		FChromaticUploadParameters* Upload = GraphBuilder.AllocParameters<FChromaticUploadParameters>();
		Upload->Texture = Input;
		GraphBuilder.AddPass(RDG_EVENT_NAME("Chromatic.Upload"), Upload, ERDGPassFlags::Readback,
			[Upload, Generator, &Scenario, InputOffset, InputExtent](FRHICommandListImmediate& RHICmdList)
		{
			uint32 Stride = 0;
			uint8* Data = static_cast<uint8*>(RHICmdList.LockTexture2D(Upload->Texture->GetRHI(), 0, RLM_WriteOnly, Stride, false));
			for (int32 Y = 0; Y < InputExtent.Y; ++Y)
			{
				FLinearColor* Row = reinterpret_cast<FLinearColor*>(Data + Y * Stride);
				for (int32 X = 0; X < InputExtent.X; ++X)
				{
					const FIntPoint Pixel = FIntPoint(X, Y) - InputOffset;
					Row[X] = Pixel.X >= 0 && Pixel.Y >= 0 && Pixel.X < Scenario.Size.X && Pixel.Y < Scenario.Size.Y
						? ConvertColor(Generator(Pixel.X, Pixel.Y), Scenario, true) : FLinearColor(8, 16, 32, 0.95f);
				}
			}
			RHICmdList.UnlockTexture2D(Upload->Texture->GetRHI(), 0, false);
		});
		FPassInputArray Inputs;
		FPassInput& InputPass = Inputs.GetInputs().AddDefaulted_GetRef();
		InputPass.Texture = FScreenPassTexture(Input, InputRect);
		InputPass.Metadata.Encoding = Scenario.Encoding;
		InputPass.Metadata.bInvertedAlpha = Scenario.bInvertedAlpha;
		InputPass.Metadata.Filter = SF_Point;
		Inputs.OverrideOutput = FScreenPassRenderTarget(Output, OutputRect, ERenderTargetLoadAction::ENoAction);
		FPassContext Context;
		Context.OutputViewRect = OutputRect;
		Proxy.Add(GraphBuilder, View, Inputs, Context);
		AddEnqueueCopyPass(GraphBuilder, &Readback, Output);
	}, [&Readback, &Scenario, &Pixels, OutputOffset](FRHICommandListImmediate& RHICmdList)
	{
		int32 RowPitchInPixels = 0;
		const FLinearColor* Data = static_cast<const FLinearColor*>(Readback.Lock(RowPitchInPixels));
		check(Data);
		for (int32 Y = 0; Y < Scenario.Size.Y; ++Y)
		{
			const FLinearColor* Row = Data + (Y + OutputOffset.Y) * RowPitchInPixels;
			for (int32 X = 0; X < Scenario.Size.X; ++X)
			{
				Pixels[Y * Scenario.Size.X + X] = ConvertColor(Row[X + OutputOffset.X], Scenario, false);
			}
		}
		Readback.Unlock();
	});
	return Pixels;
}

static float MaxDifference(const TArray<FLinearColor>& Left, const TArray<FLinearColor>& Right)
{
	check(Left.Num() == Right.Num());
	float Difference = 0;
	for (int32 Index = 0; Index < Left.Num(); ++Index)
	{
		for (int32 Channel = 0; Channel < 4; ++Channel)
		{
			const float ChannelDifference = FMath::Abs(Left[Index].Component(Channel) - Right[Index].Component(Channel));
			if (!FMath::IsFinite(ChannelDifference))
			{
				// Invalid pixels must fail both similarity and difference checks.
				return std::numeric_limits<float>::quiet_NaN();
			}
			Difference = FMath::Max(Difference, ChannelDifference);
		}
	}
	return Difference;
}
} // namespace Chromatic

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticSpectrumTest, "Composite.UnitTests.ChromaticSpectrum",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FCompositeChromaticSpectrumTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	const double Nd = Proxy.RefractiveIndex(587.56);
	TestEqual(TEXT("N-BK7 refractive index"), Nd, 1.51680, 0.00001);
	TestEqual(TEXT("N-BK7 Abbe number"), (Nd - 1) / (Proxy.RefractiveIndex(486.13) - Proxy.RefractiveIndex(656.27)), 64.17, 0.02);
	for (ECompositeChromaticQuality Quality : {ECompositeChromaticQuality::Low, ECompositeChromaticQuality::Medium, ECompositeChromaticQuality::High})
	{
		Proxy.Quality = Quality;
		const FCompositeChromaticSpectrum Spectrum = Proxy.BuildSpectrum();
		TestEqual(TEXT("Quality sample count"), Spectrum.NumSamples, Quality == ECompositeChromaticQuality::Low ? 8 : Quality == ECompositeChromaticQuality::Medium ? 16 : 64);
		FVector3f Sum(0, 0, 0);
		for (int32 Index = 0; Index < Spectrum.NumSamples; ++Index)
		{
			Sum += FVector3f(Spectrum.Samples[Index]);
		}
		TestTrue(TEXT("Per-channel weights sum to one"), Sum.Equals(FVector3f(1, 1, 1), 1e-6f));
	}
	for (float Amount : {0.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
	{
		Proxy.Amount = Amount;
		TestTrue(TEXT("Neutral or non-finite amount is identity"), Proxy.BuildSpectrum().bIdentity);
	}
	Proxy.Amount = 100;
	Proxy.bCustomColorShifts = true;
	Proxy.CustomShift = FVector3f(-100, 100, -100);
	for (const FVector4f& Sample : Proxy.BuildSpectrum().LUT)
	{
		TestTrue(TEXT("Extreme custom shift remains bounded"), FMath::IsFinite(Sample.W) && FMath::Abs(Sample.W) <= 400.0001f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticControlsTest, "Composite.UnitTests.ChromaticControls",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FCompositeChromaticControlsTest::RunTest(const FString& Parameter)
{
	UCompositePassChromaticAberration* Object = NewObject<UCompositePassChromaticAberration>();
	Object->Amount = 0;
	TestFalse(TEXT("Neutral pass inactive"), Object->GetIsActive());
	Object->bDebugOverlay = true;
	TestTrue(TEXT("Overlay-only pass active"), Object->GetIsActive());
	Object->SetIsEnabled(false);
	TestFalse(TEXT("Disabled pass inactive"), Object->GetIsActive());
	Object->SetIsEnabled(true);
	Object->Amount = -12;
	Object->CenterFalloff = 0.75f;
	Object->bCustomColorShifts = true;
	Object->RedShift = -0.7f;
	Object->GreenShift = 0.2f;
	Object->BlueShift = 1.2f;
	Object->Quality = ECompositeChromaticQuality::High;
	Object->Center = FVector2D(0.2, 0.7);
	Object->bTemporalDither = false;
	Object->bDebugSpreadGraph = true;
	Object->PreviewRange = 250;
	Object->OverlayOpacity = 0.4f;
	FRenderWork RenderWork;
	FCompositeTraversalContext Context;
	const FCompositePassChromaticAberrationProxy* Proxy = static_cast<FCompositePassChromaticAberrationProxy*>(Object->GetProxy(MakeExternalInput(ResourceId::BuiltInCRP), Context, *RenderWork.FrameAllocator));
	TestEqual(TEXT("Amount copied"), Proxy->Amount, Object->Amount);
	TestEqual(TEXT("Falloff copied"), Proxy->CenterFalloff, Object->CenterFalloff);
	TestTrue(TEXT("Custom controls copied"), Proxy->bCustomColorShifts && Proxy->CustomShift.Equals(FVector3f(-0.7f, 0.2f, 1.2f)));
	TestTrue(TEXT("Quality and center copied"), Proxy->Quality == Object->Quality && Proxy->Center.Equals(FVector2f(Object->Center)));
	TestTrue(TEXT("Dither and overlay controls copied"), !Proxy->bTemporalDither && Proxy->bDebugOverlay && Proxy->bDebugSpreadGraph);
	TestEqual(TEXT("Preview range copied"), Proxy->PreviewRange, Object->PreviewRange);
	TestEqual(TEXT("Overlay opacity copied"), Proxy->OverlayOpacity, Object->OverlayOpacity);
	Object->bDebugOverlay = false;
	Object->RedShift = Object->GreenShift = Object->BlueShift = 0;
	TestFalse(TEXT("Zero custom shifts inactive"), Object->GetIsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticIdentityTest, "Composite.UnitTests.ChromaticIdentity",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCompositeChromaticIdentityTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Amount = 0;
	const auto Generator = [](int32 X, int32 Y) { return FLinearColor(X / 64.0f, Y / 32.0f, 0.15f, (X + Y) / 96.0f); };
	const TArray<FLinearColor> Pixels = Chromatic::Render(Proxy, Generator);
	for (int32 Index = 0; Index < Pixels.Num(); ++Index)
	{
		TestTrue(TEXT("Identity preserves input"), Pixels[Index].Equals(Generator(Index % 64, Index / 64), 1e-6f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticUniformTest, "Composite.UnitTests.ChromaticUniform",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCompositeChromaticUniformTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Amount = 80;
	const FLinearColor Color(0.12f, 0.3f, 0.06f, 0.4f);
	for (EEncoding Encoding : {EEncoding::Linear, EEncoding::Gamma, EEncoding::sRGB})
	{
		for (bool bInverted : {false, true})
		{
			for (bool bDither : {false, true})
			{
				Chromatic::FScenario Scenario;
				Scenario.Encoding = Encoding;
				Scenario.Gamma = 1.8f;
				Scenario.bInvertedAlpha = bInverted;
				Proxy.bTemporalDither = bDither;
				const TArray<FLinearColor> Pixels = Chromatic::Render(Proxy, [Color](int32, int32) { return Color; }, Scenario);
				for (const FLinearColor& Pixel : Pixels)
				{
					TestTrue(TEXT("Flat field preserves color and coverage"), Pixel.Equals(Color, 1e-3f));
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticWarpTest, "Composite.UnitTests.ChromaticWarp",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCompositeChromaticWarpTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Amount = 80;
	Proxy.bCustomColorShifts = true;
	Proxy.CustomShift = FVector3f(1, 1, 1);
	Proxy.Center = FVector2f(0.25f, 0.75f);
	Proxy.bTemporalDither = false;
	Chromatic::FScenario Scenario;
	Scenario.Size = FIntPoint(66, 34);
	Scenario.bInvertedAlpha = true;
	const auto Ramp = [](int32 X, int32 Y) { return FLinearColor((X + 0.5f) / 66, (Y + 0.5f) / 34, 0.1f, 0.2f + 0.6f * (X + 0.5f) / 66); };
	const TArray<FLinearColor> Baseline = Chromatic::Render(Proxy, Ramp, Scenario);
	const float Scale = 1 + 80.0f / (960 * FMath::Sqrt(1 + FMath::Square(34.0f / 66)));
	const float U = 0.25f + (50.5f / 66 - 0.25f) / Scale;
	const float V = 0.75f + (10.5f / 34 - 0.75f) / Scale;
	TestTrue(TEXT("Equal shifts give analytic magnification and alpha"), Baseline[10 * 66 + 50].Equals(FLinearColor(U, V, 0.1f, 0.2f + 0.6f * U), 5e-4f));
	Proxy.CenterFalloff = 1;
	const TArray<FLinearColor> Protected = Chromatic::Render(Proxy, Ramp, Scenario);
	TestTrue(TEXT("Center remains unchanged"), Protected[25 * 66 + 16].Equals(Ramp(16, 25), 5e-4f));
	TestTrue(TEXT("Far corner retains original strength"), Protected[65].Equals(Baseline[65], 5e-4f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticDirectionTest, "Composite.UnitTests.ChromaticDirection",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCompositeChromaticDirectionTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	Proxy.bTemporalDither = false;
	for (float Amount : {40.0f, -40.0f})
	{
		Proxy.Amount = Amount;
		const TArray<FLinearColor> Pixels = Chromatic::Render(Proxy, [](int32 X, int32) { const float Value = (X + 0.5f) / 64; return FLinearColor(Value, Value, Value, 1); });
		const FLinearColor& Color = Pixels[16 * 64 + 52];
		TestTrue(TEXT("Red outward and blue inward, reversed by negative Amount"), (Color.R - Color.G) * Amount > 0.04f && (Color.G - Color.B) * Amount > 0.04f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticFilteringTest, "Composite.UnitTests.ChromaticFiltering",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCompositeChromaticFilteringTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Amount = 40;
	Proxy.bCustomColorShifts = true;
	Proxy.CustomShift = FVector3f(1, 1, 1);
	Proxy.bTemporalDither = false;
	const auto Step = [](int32 X, int32) { const float Value = X >= 48 ? 0.9f : 0.01f; return FLinearColor(Value, Value, Value, 0.2f + 0.7f * Value); };
	const TArray<FLinearColor> Linear = Chromatic::Render(Proxy, Step);
	TestTrue(TEXT("Edge exercises interpolation"), Linear[16 * 64 + 48].R > 0.05f && Linear[16 * 64 + 48].R < 0.85f);
	for (EEncoding Encoding : {EEncoding::sRGB, EEncoding::Gamma})
	{
		Chromatic::FScenario Scenario;
		Scenario.Encoding = Encoding;
		Scenario.Gamma = 1.8f;
		const TArray<FLinearColor> Encoded = Chromatic::Render(Proxy, Step, Scenario);
		// Allows FP16 decode storage and hardware bilinear precision; nonlinear filtering differs far more.
		TestTrue(TEXT("Decode before filtering, including non-default gamma"), Chromatic::MaxDifference(Linear, Encoded) < 2e-3f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticDitherTest, "Composite.UnitTests.ChromaticDither",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCompositeChromaticDitherTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Amount = 100;
	Proxy.Quality = ECompositeChromaticQuality::Low;
	Proxy.bTemporalDither = false;
	const auto Pattern = [](int32 X, int32 Y) { const float Value = ((X / 3 + Y / 3) % 2) != 0 ? 0.8f : 0.05f; return FLinearColor(Value, Value, Value, 1); };
	Chromatic::FScenario Scenario;
	const TArray<FLinearColor> NoDither = Chromatic::Render(Proxy, Pattern, Scenario);
	Scenario.Frame = 1;
	TestEqual(TEXT("Dither off is stable across frames"), Chromatic::MaxDifference(NoDither, Chromatic::Render(Proxy, Pattern, Scenario)), 0.0f);
	Proxy.bTemporalDither = true;
	const TArray<FLinearColor> First = Chromatic::Render(Proxy, Pattern, Scenario);
	TestEqual(TEXT("Same frame repeats the pattern"), Chromatic::MaxDifference(First, Chromatic::Render(Proxy, Pattern, Scenario)), 0.0f);
	Scenario.Frame = 2;
	TestTrue(TEXT("New frame changes the pattern"), Chromatic::MaxDifference(First, Chromatic::Render(Proxy, Pattern, Scenario)) > 1e-4f);
	Scenario.FrameOverride = 1;
	TestEqual(TEXT("Frame override takes priority"), Chromatic::MaxDifference(First, Chromatic::Render(Proxy, Pattern, Scenario)), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeChromaticOverlayTest, "Composite.UnitTests.ChromaticOverlay",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCompositeChromaticOverlayTest::RunTest(const FString& Parameter)
{
	FCompositePassChromaticAberrationProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Amount = 0;
	Proxy.bDebugOverlay = true;
	Proxy.OverlayOpacity = 0.5f;
	const FLinearColor Background(0.1f, 0.2f, 0.05f, 0.25f);
	const TArray<FLinearColor> Pixels = Chromatic::Render(Proxy, [Background](int32, int32) { return Background; });
	TestTrue(TEXT("Outside panel unchanged"), Pixels[8 * 64 + 48].Equals(Background, 1e-6f));
	const FLinearColor& Inside = Pixels[25 * 64 + 12];
	TestEqual(TEXT("Panel uses source-over alpha"), Inside.A, 0.5f + Background.A * 0.5f, 1e-6f);
	const bool bFiniteRGB = FMath::IsFinite(Inside.R) && FMath::IsFinite(Inside.G) && FMath::IsFinite(Inside.B);
	const float RGBDifference = FMath::Max3(FMath::Abs(Inside.R - Background.R), FMath::Abs(Inside.G - Background.G), FMath::Abs(Inside.B - Background.B));
	TestTrue(TEXT("Panel changes RGB with finite values"), bFiniteRGB && RGBDifference > 1e-3f);
	return true;
}
} // namespace UE::Composite::Tests
#endif
