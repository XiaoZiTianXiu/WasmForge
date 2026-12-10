// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "HAL/UnrealMemory.h"
#include "Math/Color.h"
#include "Math/Float16Color.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Passes/CompositeCorePassProxy.h"
#include "Passes/CompositePassResample.h"
#include "RHI.h"
#include "RHICommandList.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneRenderingAllocator.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "SceneTexturesConfig.h"
#include "ShaderParameterStruct.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/CompositeTestHelpers.h"
#include "UObject/UObjectGlobals.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace UE::Composite::Tests
{

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_SHADER_PARAMETER_STRUCT(FResampleTestUploadParameters, )
	RDG_TEXTURE_ACCESS(InputTexture, ERHIAccess::CopyDest)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FResampleTestDownloadParameters, )
	RDG_TEXTURE_ACCESS(OutputTexture, ERHIAccess::CopySrc)
END_SHADER_PARAMETER_STRUCT()

namespace Resample  // unique name prevents symbol collision in unity builds
{

/** Optional overrides letting a scenario exercise the non-default input shapes. */
struct FResampleScenarioOptions
{
	float DisplayGamma = 0.0f;
	EPixelFormat InputFormat = PF_A32B32G32R32F;
	bool bOverrideOutput = true;
	FIntPoint InputViewSize = GTestViewSize;
	FIntPoint OutputViewOffset = FIntPoint::ZeroValue;
	/** Marks the input as carrying UE scene color's inverted alpha convention. */
	bool bInvertedAlpha = false;

	/**
	 * Allocates the input larger than the view and places the content at this offset, so the pass sees
	 * a sub-rect of a bigger texture -- the normal shape of a pooled render target in production, and
	 * the case the FScreenTransform chain and the UV clamp exist for.
	 */
	FIntPoint InputViewOffset = FIntPoint::ZeroValue;

	/** Padding added to the input texture extent beyond the view rect. */
	FIntPoint InputPadding = FIntPoint::ZeroValue;

	/**
	 * Encoding the input's texel values are declared to be in. The generator's numbers are written to
	 * the texture verbatim either way -- this only tells the pass how to interpret them, which is
	 * exactly the production case of an sRGB plate sitting in a float buffer.
	 */
	UE::CompositeCore::EEncoding Encoding = UE::CompositeCore::EEncoding::Linear;
};

/** Fills the input texture from a per-texel generator, then runs the proxy and reads back one texel. */
static void RunResampleScenario(
	const UE::Composite::Private::FCompositePassResampleProxy& InProxy,
	TFunctionRef<FLinearColor(int32 /*Col*/, int32 /*Row*/)> InGenerator,
	FIntPoint InReadTexel,
	FLinearColor& OutResult,
	const TCHAR* InDebugName,
	const FResampleScenarioOptions& InOptions = FResampleScenarioOptions(),
	EPixelFormat* OutOutputFormat = nullptr)
{
	using namespace UE::CompositeCore;

	FCompositeTestView TestView(InOptions.DisplayGamma);
	DispatchAndWait(TestView.Get(),
		[&OutResult, &InProxy, &InGenerator, InReadTexel, InDebugName, &InOptions, OutOutputFormat](FRDGBuilder& GraphBuilder, const FSceneView& View)
		{
			const FIntRect PixelRect(InOptions.OutputViewOffset, InOptions.OutputViewOffset + GTestViewSize);

			// Exercise independently offset input and output view rectangles.
			const FIntPoint InputExtent = InOptions.InputViewSize + InOptions.InputViewOffset + InOptions.InputPadding;
			const FIntRect InputRect(InOptions.InputViewOffset, InOptions.InputViewOffset + InOptions.InputViewSize);

			const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
				InputExtent, InOptions.InputFormat,
				FClearValueBinding::Black, ETextureCreateFlags::None);
			FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("ResampleTest.Input"));

			const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
				GTestViewSize + InOptions.OutputViewOffset, PF_A32B32G32R32F,
				FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable);
			FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("ResampleTest.Output"));

			{
				FResampleTestUploadParameters* Params = GraphBuilder.AllocParameters<FResampleTestUploadParameters>();
				Params->InputTexture = InputTexture;

				GraphBuilder.AddPass(
					RDG_EVENT_NAME("ResampleTest.Upload[%s]", InDebugName), Params,
					ERDGPassFlags::Readback,
					[Params, &InGenerator, &InOptions, InputExtent](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						void* Data = RHICmdList.LockTexture2D(Params->InputTexture->GetRHI(), 0, RLM_WriteOnly, Stride, false);
						for (int32 Row = 0; Row < InputExtent.Y; ++Row)
						{
							uint8* RowData = static_cast<uint8*>(Data) + Row * Stride;
							for (int32 Col = 0; Col < InputExtent.X; ++Col)
							{
								const int32 ViewCol = Col - InOptions.InputViewOffset.X;
								const int32 ViewRow = Row - InOptions.InputViewOffset.Y;

								FLinearColor Value;
								if (ViewCol >= 0 && ViewCol < InOptions.InputViewSize.X && ViewRow >= 0 && ViewRow < InOptions.InputViewSize.Y)
								{
									Value = InGenerator(ViewCol, ViewRow);
								}
								else
								{
									// Poison outside the view rect. Any of this bleeding into the result
									// means the UV clamp or the transform chain is wrong.
									Value = FLinearColor(8.0f, 16.0f, 32.0f, 0.95f);
								}

								if (InOptions.bInvertedAlpha)
								{
									Value.A = 1.0f - Value.A;
								}

								if (InOptions.InputFormat == PF_FloatRGBA)
								{
									reinterpret_cast<FFloat16Color*>(RowData)[Col] = FFloat16Color(Value);
								}
								else
								{
									reinterpret_cast<FLinearColor*>(RowData)[Col] = Value;
								}
							}
						}
						RHICmdList.UnlockTexture2D(Params->InputTexture->GetRHI(), 0, false);
					});
			}

			FPassInputArray Inputs;
			{
				FPassInput& In = Inputs.GetInputs().AddDefaulted_GetRef();
				In.Texture                = FScreenPassTexture{ InputTexture, InputRect };
				In.Metadata.Filter        = SF_Point;
				In.Metadata.bInvertedAlpha = InOptions.bInvertedAlpha;
				In.Metadata.Encoding      = InOptions.Encoding;
			}
			if (InOptions.bOverrideOutput)
			{
				Inputs.OverrideOutput = FScreenPassRenderTarget{
					FScreenPassTexture{ OutputTexture, PixelRect }, ERenderTargetLoadAction::ENoAction };
			}

			FPassContext PassContext;
			PassContext.OutputViewRect = PixelRect;

			// Automatic output allocation must be tested against a narrower scene-color format.
			const FSceneTexturesConfig SavedConfig = FSceneTexturesConfig::Get();
			if (!InOptions.bOverrideOutput)
			{
				FSceneTexturesConfig Config = SavedConfig;
				Config.ColorFormat = PF_FloatRGBA;
				FSceneTexturesConfig::Set(Config);
			}
			const FPassTexture PassResult = InProxy.Add(GraphBuilder, View, Inputs, PassContext);
			if (!InOptions.bOverrideOutput)
			{
				FSceneTexturesConfig::Set(SavedConfig);
			}
			OutputTexture = PassResult.Texture.Texture;
			const FIntPoint OutputOrigin = PassResult.Texture.ViewRect.Min;
			if (OutOutputFormat)
			{
				*OutOutputFormat = OutputTexture->Desc.Format;
			}

			{
				FResampleTestDownloadParameters* Params = GraphBuilder.AllocParameters<FResampleTestDownloadParameters>();
				Params->OutputTexture = OutputTexture;

				FLinearColor* ResultPtr = &OutResult;
				GraphBuilder.AddPass(
					RDG_EVENT_NAME("ResampleTest.Download[%s]", InDebugName), Params,
					ERDGPassFlags::Readback,
					[ResultPtr, Params, InReadTexel, OutputOrigin, &InOptions](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						const void* Data = RHICmdList.LockTexture2D(Params->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
						const uint8* RowData = static_cast<const uint8*>(Data) + (InReadTexel.Y + OutputOrigin.Y) * Stride;
						if (Params->OutputTexture->Desc.Format == PF_FloatRGBA)
						{
							*ResultPtr = reinterpret_cast<const FFloat16Color*>(RowData)[InReadTexel.X + OutputOrigin.X].GetFloats();
						}
						else
						{
							*ResultPtr = reinterpret_cast<const FLinearColor*>(RowData)[InReadTexel.X + OutputOrigin.X];
						}
						RHICmdList.UnlockTexture2D(Params->OutputTexture->GetRHI(), 0, false);

						// Return alpha in the logical convention so every test asserts the same way; the
						// pass is expected to emit it in whichever convention it received.
						if (InOptions.bInvertedAlpha)
						{
							ResultPtr->A = 1.0f - ResultPtr->A;
						}
					});
			}
		});
}

}  // namespace Resample

// Resampling a constant field must return the same constant, whatever the filter: the kernel
// weights are normalized by their own sum. This is the cheapest check that catches an
// unnormalized kernel, a truncated tap loop, or a filter whose support and weight function
// disagree -- including the bicubics and Lanczos3, whose negative lobes make the sum non-obvious.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResamplePassTest, "Composite.UnitTests.ResamplePass",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResamplePassTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	struct FFilterCase
	{
		const TCHAR* Label;
		ECompositeResamplingFilter Filter;
	};

	static const FFilterCase Cases[] =
	{
		{ TEXT("Point"),             ECompositeResamplingFilter::Point             },
		{ TEXT("Box"),               ECompositeResamplingFilter::Box               },
		{ TEXT("Bilinear"),          ECompositeResamplingFilter::Bilinear          },
		{ TEXT("BicubicCatmullRom"), ECompositeResamplingFilter::BicubicCatmullRom },
		{ TEXT("BicubicBSpline"),    ECompositeResamplingFilter::BicubicBSpline    },
		{ TEXT("Lanczos3"),          ECompositeResamplingFilter::Lanczos3          },
	};

	// Both axes shrink, so all four resample passes run rather than being skipped as no-ops.
	const FIntPoint TargetSize(GTestViewSize.X / 2, GTestViewSize.Y / 2);
	const FLinearColor Uniform(0.5f, 0.25f, 0.75f, 0.8f);

	// FP16 intermediates plus multi-tap accumulation; tight enough to catch a real kernel error.
	constexpr float Tolerance = 2e-3f;

	for (const FFilterCase& Case : Cases)
	{
		FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
		Proxy.Mode             = ECompositePassResampleMode::Resolution;
		Proxy.TargetResolution = TargetSize;
		Proxy.DownsampleFilter = Case.Filter;
		Proxy.UpsampleFilter   = Case.Filter;

		FLinearColor Result = FLinearColor::Black;
		RunResampleScenario(Proxy,
			[Uniform](int32, int32)
			{
				return Uniform;
			},
			FIntPoint(GTestViewSize.X / 2, GTestViewSize.Y / 2),
			Result, Case.Label);

		UTEST_EQUAL_TOLERANCE(Case.Label, Result.R, Uniform.R, Tolerance);
		UTEST_EQUAL_TOLERANCE(Case.Label, Result.G, Uniform.G, Tolerance);
		UTEST_EQUAL_TOLERANCE(Case.Label, Result.B, Uniform.B, Tolerance);
		UTEST_EQUAL_TOLERANCE(Case.Label, Result.A, Uniform.A, Tolerance);
	}

	return true;
}

// With the target resolution equal to the output resolution there is nothing to degrade, and the
// pass must hand the input through untouched rather than paying for a round trip that reproduces
// it. A high-frequency pattern makes this meaningful: any resampling at all would soften it.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResamplePassIdentityTest, "Composite.UnitTests.ResamplePassIdentity",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResamplePassIdentityTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	// Alternating columns: black on even, white on odd.
	auto Stripes = [](int32 Col, int32) -> FLinearColor
	{
		return (Col % 2 == 0) ? FLinearColor(0.0f, 0.0f, 0.0f, 0.0f) : FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
	};

	FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Mode             = ECompositePassResampleMode::Resolution;
	Proxy.TargetResolution = GTestViewSize;
	// Deliberately soft filters: if the early-out is missed, the stripes blur and the test fails.
	Proxy.DownsampleFilter = ECompositeResamplingFilter::BicubicBSpline;
	Proxy.UpsampleFilter   = ECompositeResamplingFilter::BicubicBSpline;

	const int32 CenterRow = GTestViewSize.Y / 2;

	FLinearColor EvenColumn = FLinearColor::Black;
	RunResampleScenario(Proxy, Stripes, FIntPoint(30, CenterRow), EvenColumn, TEXT("IdentityEven"));

	FLinearColor OddColumn = FLinearColor::Black;
	RunResampleScenario(Proxy, Stripes, FIntPoint(31, CenterRow), OddColumn, TEXT("IdentityOdd"));

	// A pass-through is an exact copy, so this can be asserted far tighter than a filtered result.
	constexpr float Tolerance = 1e-5f;

	UTEST_EQUAL_TOLERANCE("Even column is untouched black", EvenColumn.R, 0.0f, Tolerance);
	UTEST_EQUAL_TOLERANCE("Even column alpha is untouched", EvenColumn.A, 0.0f, Tolerance);
	UTEST_EQUAL_TOLERANCE("Odd column is untouched white", OddColumn.R, 1.0f, Tolerance);
	UTEST_EQUAL_TOLERANCE("Odd column alpha is untouched", OddColumn.A, 1.0f, Tolerance);

	return true;
}

// A period-four signal distinguishes Box from a tent and exposes half/whole-texel shifts.
// The oracle integrates piecewise-constant source pixels in pixel-edge coordinates; it does not
// duplicate the shader's center-based support enumeration.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResamplePassBoxAverageTest, "Composite.UnitTests.ResamplePassBoxAverage",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResamplePassBoxAverageTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	auto Signal = [](int32 Col, int32) -> FLinearColor
	{
		constexpr float Values[] = { 0.0f, 0.2f, 0.9f, 0.4f };
		const float V = Values[Col % 4];
		return FLinearColor(V, 0.1f + 0.5f * V, 0.7f - 0.3f * V, 0.15f + 0.45f * V);
	};

	for (const int32 TargetWidth : { 32, 40, 24, 96 })
	{
		FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
		Proxy.TargetResolution = FIntPoint(TargetWidth, GTestViewSize.Y);
		Proxy.DownsampleFilter = ECompositeResamplingFilter::Box;
		Proxy.UpsampleFilter = ECompositeResamplingFilter::Point;
		for (const int32 ReadCol : { 0, 2, 5, 13, 62, 63 })
		{
			const int32 Bin = FMath::FloorToInt((ReadCol + 0.5f) * TargetWidth / GTestViewSize.X);
			const double Left = static_cast<double>(Bin) * GTestViewSize.X / TargetWidth;
			const double Right = static_cast<double>(Bin + 1) * GTestViewSize.X / TargetWidth;
			FLinearColor Expected(0, 0, 0, 0);
			for (int32 Col = 0; Col < GTestViewSize.X; ++Col)
			{
				const double Overlap = FMath::Max(0.0, FMath::Min(Right, Col + 1.0) - FMath::Max(Left, static_cast<double>(Col)));
				Expected += Signal(Col, 0) * static_cast<float>(Overlap / (Right - Left));
			}
			FLinearColor Actual;
			RunResampleScenario(Proxy, Signal, FIntPoint(ReadCol, 16), Actual, TEXT("BoxFootprint"));
			const FString Label = FString::Printf(TEXT("Target %d, output %d"), TargetWidth, ReadCol);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.R, Expected.R, 2e-3f);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.G, Expected.G, 2e-3f);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.B, Expected.B, 2e-3f);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.A, Expected.A, 2e-3f);
		}
	}
	return true;
}

// One 2:1 axis reduction goes directly to the output. With an even number of passes, deleting
// one of the two per-pass alpha inversions can cancel across passes and hide the bug.
// Removing BOTH inversions is mathematically equivalent for normalized linear alpha filtering;
// this test asserts the observable alpha contract, not the presence of redundant operations.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResamplePassInputConventionsTest, "Composite.UnitTests.ResamplePassInputConventions",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResamplePassInputConventionsTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;
	auto Ramp = [](int32 X, int32 Y)
	{
		return FLinearColor(0.1f + 0.004f * X, 0.15f + 0.007f * Y, 0.35f, 0.2f + 0.002f * X + 0.003f * Y);
	};
	for (const bool bVertical : { false, true })
	{
		for (const bool bInverted : { false, true })
		{
			FResampleScenarioOptions Options;
			Options.InputViewSize = bVertical ? FIntPoint(64, 64) : FIntPoint(128, 32);
			Options.InputViewOffset = FIntPoint(7, 3);
			Options.InputPadding = FIntPoint(9, 5);
			Options.OutputViewOffset = FIntPoint(5, 7);
			Options.bInvertedAlpha = bInverted;
			FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
			Proxy.TargetResolution = GTestViewSize;
			Proxy.DownsampleFilter = ECompositeResamplingFilter::Bilinear;
			for (const FIntPoint Read : { FIntPoint(0, 0), FIntPoint(63, 0), FIntPoint(0, 31), FIntPoint(63, 31) })
			{
				// At 2:1 the tent weights are 1/8, 3/8, 3/8, 1/8. The outer tap at
				// either image boundary is outside the view and must repeat the boundary pixel.
				constexpr float Weights[] = { 0.125f, 0.375f, 0.375f, 0.125f };
				FLinearColor Expected(0, 0, 0, 0);
				for (int32 Tap = 0; Tap < 4; ++Tap)
				{
					const int32 X = bVertical ? Read.X : FMath::Clamp(2 * Read.X - 1 + Tap, 0, Options.InputViewSize.X - 1);
					const int32 Y = bVertical ? FMath::Clamp(2 * Read.Y - 1 + Tap, 0, Options.InputViewSize.Y - 1) : Read.Y;
					Expected += Ramp(X, Y) * Weights[Tap];
				}
				FLinearColor Actual;
				RunResampleScenario(Proxy, Ramp, Read, Actual, TEXT("ConventionsEdge"), Options);
				UTEST_EQUAL_TOLERANCE("Sub-rect edge R", Actual.R, Expected.R, 2e-3f);
				UTEST_EQUAL_TOLERANCE("Sub-rect edge G", Actual.G, Expected.G, 2e-3f);
				UTEST_EQUAL_TOLERANCE("Sub-rect edge B", Actual.B, Expected.B, 2e-3f);
				UTEST_EQUAL_TOLERANCE("Non-fixed-point alpha", Actual.A, Expected.A, 2e-3f);
			}
		}
	}
	return true;
}

// The claim under test is that filtering encoded data is wrong and that the option fixes it, so the
// test has to distinguish "averaged the numbers" from "averaged the light the numbers stand for".
// Both runs use the same input, declared sRGB; only the option moves.
//
// The input alternates columns between two levels, and the X axis is halved with Box and scaled back.
// At a 2x reduction Box covers exactly one adjacent pair, so each intermediate texel is the mean of one
// dark and one bright texel and the intermediate is uniform -- after which the scale back up reproduces
// it, whatever the filter. That the pattern is invariant under the kernel is the point here (it is why
// it makes a weak test of the kernel itself): it leaves the encoding as the only thing that can move
// the result, so neither assertion below can be satisfied by a filtering accident.
//
// sRGB encoding is concave, so averaging encoded values underestimates their linear-light mean. Filtering
// the encoded numbers gives the plain mean 0.5; decoding first gives Encode((D(0.2) + D(0.8)) / 2) =
// 0.5999. Dropping the decode lands on Encode(0.5) = 0.7354; dropping the encode gives 0.3185. No half of
// the bracket passes on its own.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResamplePassLinearSpaceTest, "Composite.UnitTests.ResamplePassLinearSpace",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResamplePassLinearSpaceTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	// Alpha alternates too, on a different pair. It carries no encoding, so it must land on the plain
	// mean in both runs -- a bracket applied to the whole float4 rather than to .rgb would move it.
	auto AlternatingColumns = [](int32 Col, int32) -> FLinearColor
	{
		return (Col % 2 == 0) ? FLinearColor(0.2f, 0.2f, 0.2f, 0.2f)
		                      : FLinearColor(0.8f, 0.8f, 0.8f, 0.6f);
	};

	// Halve X only, so the chain is two horizontal steps: the first decodes, the second re-encodes.
	// Leaving Y alone keeps the vertical passes out of it entirely.
	const FIntPoint TargetSize(GTestViewSize.X / 2, GTestViewSize.Y);

	FResampleScenarioOptions Options;
	Options.Encoding = EEncoding::sRGB;

	const FIntPoint ReadTexel(GTestViewSize.X / 2, GTestViewSize.Y / 2);

	// Encode((D(0.2) + D(0.8)) / 2), with the exact sRGB piecewise curve from GammaCorrectionCommon.ush.
	constexpr float EncodedMean = 0.5f;
	constexpr float LinearMeanReEncoded = 0.5999f;
	constexpr float AlphaMean = 0.4f;

	// FP16 intermediates through two draws, then a transfer function on the way out.
	constexpr float Tolerance = 2e-3f;

	FLinearColor Encoded = FLinearColor::Black;
	{
		FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
		Proxy.Mode                 = ECompositePassResampleMode::Resolution;
		Proxy.TargetResolution     = TargetSize;
		Proxy.DownsampleFilter     = ECompositeResamplingFilter::Box;
		Proxy.UpsampleFilter       = ECompositeResamplingFilter::Bilinear;
		Proxy.bFilterInLinearSpace = false;

		RunResampleScenario(Proxy, AlternatingColumns, ReadTexel, Encoded, TEXT("LinearSpaceOff"), Options);
	}

	FLinearColor Linear = FLinearColor::Black;
	{
		FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
		Proxy.Mode                 = ECompositePassResampleMode::Resolution;
		Proxy.TargetResolution     = TargetSize;
		Proxy.DownsampleFilter     = ECompositeResamplingFilter::Box;
		Proxy.UpsampleFilter       = ECompositeResamplingFilter::Bilinear;
		Proxy.bFilterInLinearSpace = true;

		RunResampleScenario(Proxy, AlternatingColumns, ReadTexel, Linear, TEXT("LinearSpaceOn"), Options);
	}

	// Off: the encoded numbers are averaged directly, which is the current shipping behaviour.
	UTEST_EQUAL_TOLERANCE("Off averages the encoded values", Encoded.R, EncodedMean, Tolerance);
	UTEST_EQUAL_TOLERANCE("Off leaves green with the same encoded mean", Encoded.G, EncodedMean, Tolerance);
	UTEST_EQUAL_TOLERANCE("Off leaves blue with the same encoded mean", Encoded.B, EncodedMean, Tolerance);

	// On: decoded, averaged, re-encoded. Every channel, so a decode wired to .r alone would fail here.
	UTEST_EQUAL_TOLERANCE("On averages in linear and re-encodes", Linear.R, LinearMeanReEncoded, Tolerance);
	UTEST_EQUAL_TOLERANCE("On applies the bracket to green", Linear.G, LinearMeanReEncoded, Tolerance);
	UTEST_EQUAL_TOLERANCE("On applies the bracket to blue", Linear.B, LinearMeanReEncoded, Tolerance);

	// The direction is the whole point: filtering encoded data is what darkens the midpoint.
	UTEST_TRUE("Linear-space filtering is the brighter of the two", Linear.R > Encoded.R + 0.05f);

	UTEST_EQUAL_TOLERANCE("Off leaves alpha at the plain mean", Encoded.A, AlphaMean, Tolerance);
	UTEST_EQUAL_TOLERANCE("On leaves alpha at the plain mean", Linear.A, AlphaMean, Tolerance);

	return true;
}

// Encoding is metadata, not a setting the pass gets to assume: on a linear input there is no transfer
// function to undo, and turning the option on must cost nothing and change nothing. This is what makes
// it safe to leave enabled on a chain whose inputs vary. It also pins the sign convention -- a bracket
// that decoded when it meant to encode would be visible here as an unprompted shift.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResamplePassLinearSpaceInertTest, "Composite.UnitTests.ResamplePassLinearSpaceInert",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResamplePassLinearSpaceInertTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	auto AlternatingColumns = [](int32 Col, int32) -> FLinearColor
	{
		return (Col % 2 == 0) ? FLinearColor(0.2f, 0.2f, 0.2f, 0.2f)
		                      : FLinearColor(0.8f, 0.8f, 0.8f, 0.6f);
	};

	const FIntPoint TargetSize(GTestViewSize.X / 2, GTestViewSize.Y);
	const FIntPoint ReadTexel(GTestViewSize.X / 2, GTestViewSize.Y / 2);

	// Default options: EEncoding::Linear.
	FResampleScenarioOptions Options;

	FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Mode                 = ECompositePassResampleMode::Resolution;
	Proxy.TargetResolution     = TargetSize;
	Proxy.DownsampleFilter     = ECompositeResamplingFilter::Box;
	Proxy.UpsampleFilter       = ECompositeResamplingFilter::Bilinear;
	Proxy.bFilterInLinearSpace = true;

	FLinearColor Result = FLinearColor::Black;
	RunResampleScenario(Proxy, AlternatingColumns, ReadTexel, Result, TEXT("LinearSpaceInert"), Options);

	constexpr float Tolerance = 2e-3f;

	UTEST_EQUAL_TOLERANCE("A linear input is averaged plainly", Result.R, 0.5f, Tolerance);
	UTEST_EQUAL_TOLERANCE("Alpha is unaffected", Result.A, 0.4f, Tolerance);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleRuntimeLimitsTest, "Composite.UnitTests.ResamplePassRuntimeLimits",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleRuntimeLimitsTest::RunTest(const FString& Parameter)
{
	UCompositePassResample* Pass = NewObject<UCompositePassResample>();
	Pass->TargetResolution = FIntPoint(640, 0);
	Pass->bMatchAspectRatio = true;
	UTEST_TRUE("An ignored height cannot disable aspect-locked resampling", Pass->GetIsActive());

	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
	Proxy.TargetResolution = FIntPoint(MAX_int32, MAX_int32);
	FIntPoint Size = Proxy.ResolveTargetSize(FIntPoint(1920, 1080));
	UTEST_TRUE("Huge target bounded by area", static_cast<int64>(Size.X) * Size.Y <= UCompositePassResample::MaxTargetPixels);
	UTEST_EQUAL("Square aspect preserved", Size.X, Size.Y);
	Proxy.TargetResolution = FIntPoint(16384, 8192);
	Size = Proxy.ResolveTargetSize(FIntPoint(1920, 1080));
	UTEST_TRUE("Wide target bounded by area", static_cast<int64>(Size.X) * Size.Y <= UCompositePassResample::MaxTargetPixels);
	UTEST_TRUE("Aspect preserved within one pixel", FMath::Abs(Size.X - 2 * Size.Y) <= 1);
	Proxy.TargetResolution = FIntPoint(-1, 0);
	UTEST_EQUAL("Invalid resolution has safe minimum", Proxy.ResolveTargetSize(GTestViewSize), FIntPoint(1, 1));
	Proxy.TargetResolution = FIntPoint(640, MAX_int32);
	Proxy.bMatchAspectRatio = true;
	UTEST_EQUAL("Aspect lock ignores height", Proxy.ResolveTargetSize(FIntPoint(1920, 1080)), FIntPoint(640, 360));
	Proxy.TargetResolution = FIntPoint(3000, 1);
	UTEST_EQUAL("Endpoint limit preserves locked aspect",
		Proxy.ResolveTargetSize(FIntPoint(1920, 1080), FIntPoint(3840, 1080)), FIntPoint(1920, 1080));
	Proxy.TargetResolution = FIntPoint(1200, 1);
	UTEST_EQUAL("Unconstrained aspect-locked request is retained",
		Proxy.ResolveTargetSize(FIntPoint(1920, 1080), FIntPoint(3840, 1080)), FIntPoint(1200, 675));
	Proxy.bMatchAspectRatio = false;
	Proxy.TargetResolution = FIntPoint(3000, 1688);
	UTEST_EQUAL("Unlocked dimensions remain independent",
		Proxy.ResolveTargetSize(FIntPoint(1920, 1080), FIntPoint(3840, 1080)), FIntPoint(3000, 1080));
	Proxy.Mode = ECompositePassResampleMode::Scale;
	Proxy.ScalePercent = 200.0f;
	UTEST_EQUAL("Scale preserves output aspect at endpoint limit",
		Proxy.ResolveTargetSize(FIntPoint(1920, 1080), FIntPoint(3840, 1080)), FIntPoint(1920, 1080));
	UTEST_EQUAL("Scale also handles a width-limited portrait input",
		Proxy.ResolveTargetSize(FIntPoint(1080, 1920), FIntPoint(1080, 3840)), FIntPoint(1080, 1920));
	Proxy.ScalePercent = std::numeric_limits<float>::max();
	UTEST_EQUAL("Scale limited before integer conversion", Proxy.ResolveTargetSize(GTestViewSize), GTestViewSize * 4);
	for (const float Invalid : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
	{
		Proxy.ScalePercent = Invalid;
		UTEST_EQUAL("Nonfinite scale is neutral", Proxy.ResolveTargetSize(GTestViewSize), GTestViewSize);
	}
	Proxy.ScalePercent = -100.0f;
	UTEST_EQUAL("Negative scale safely bounded", Proxy.ResolveTargetSize(GTestViewSize), FIntPoint(1, 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleScale100Test, "Composite.UnitTests.ResamplePassScale100",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleScale100Test::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	UCompositePassResample* Pass = NewObject<UCompositePassResample>();
	Pass->Mode = ECompositePassResampleMode::Scale;
	Pass->ScalePercent = 100.0f;
	Pass->DownsampleFilter = ECompositeResamplingFilter::Box;
	UTEST_TRUE("Scale 100 must reach traversal because input size is not known yet", Pass->GetIsActive());
	Pass->SetIsEnabled(false);
	UTEST_FALSE("Explicitly disabled pass stays inactive", Pass->GetIsActive());
	Pass->SetIsEnabled(true);

	// Use the UObject's actual proxy, rather than bypassing activation/property forwarding.
	FRenderWork Work;
	FCompositeTraversalContext Context;
	const FCompositePassResampleProxy* Proxy = static_cast<const FCompositePassResampleProxy*>(
		Pass->GetProxy(MakeExternalInput(ResourceId::BuiltInCRP), Context, *Work.FrameAllocator));
	Resample::FResampleScenarioOptions Options;
	Options.InputViewSize = GTestViewSize * 2;
	Options.Encoding = EEncoding::sRGB;
	FLinearColor Result;
	Resample::RunResampleScenario(*Proxy,
		[](int32 Col, int32 Row)
		{
			const float V = Col % 2 == 0 ? 0.2f : 0.8f;
			return FLinearColor(V, V, V, 0.5f);
		},
		GTestViewSize / 2, Result, TEXT("Scale100UnequalEndpoints"), Options);
	UTEST_EQUAL_TOLERANCE("Scale 100 performs the selected linear-light reduction", Result.R, 0.59993083f, 2e-3f);
	UTEST_EQUAL_TOLERANCE("Scale 100 preserves alpha", Result.A, 0.5f, 2e-3f);
	// ResamplePassLargeIdentity separately verifies that matching endpoints return the input texture.
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleExtremeReductionTest, "Composite.UnitTests.ResamplePassExtremeReduction",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleExtremeReductionTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;
	FResampleScenarioOptions Options;
	Options.InputViewSize = FIntPoint(512, 32);
	FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
	Proxy.TargetResolution = FIntPoint(1, 32);
	Proxy.DownsampleFilter = ECompositeResamplingFilter::Box;
	Proxy.UpsampleFilter = ECompositeResamplingFilter::Point;
	FLinearColor Actual;
	RunResampleScenario(Proxy, [](int32 Col, int32)
	{
		return FLinearColor(Col == 0 ? 1.0f : 0.0f, Col == 511 ? 1.0f : 0.0f, 0.3f, 0.2f);
	}, FIntPoint(32, 16), Actual, TEXT("ExtremeArea"), Options);
	// Edge impulses are outside the old capped central support and would both disappear.
	UTEST_EQUAL_TOLERANCE("Whole footprint left", Actual.R, 1.0f / 512.0f, 1e-5f);
	UTEST_EQUAL_TOLERANCE("Whole footprint right", Actual.G, 1.0f / 512.0f, 1e-5f);
	UTEST_EQUAL_TOLERANCE("Uniform alpha", Actual.A, 0.2f, 1e-5f);

	// Non-power-of-eight cascades must still match a direct area integral, including when
	// intermediate-to-intermediate ratios are fractional. Each stage must preserve final-bin edges.
	struct FBoxCase
	{
		int32 InputWidth;
		int32 TargetWidth;
	};
	const FBoxCase Cases[] = { { 1920, 239 }, { 3840, 479 }, { 650, 2 }, { 2017, 27 } };
	auto Signal = [](int32 Col, int32)
	{
		const float Value = static_cast<float>((Col * 37) % 101) / 100.0f;
		return FLinearColor(Value, 0.1f + 0.5f * Value, 0.7f - 0.3f * Value, 0.15f + 0.45f * Value);
	};
	for (const FBoxCase& Case : Cases)
	{
		Options.InputViewSize.X = Case.InputWidth;
		Options.InputViewOffset = FIntPoint(7, 3);
		Options.InputPadding = FIntPoint(9, 5);
		Proxy.TargetResolution.X = Case.TargetWidth;
		for (const int32 ReadCol : { 0, 13, 32, 63 })
		{
			const int32 Bin = FMath::FloorToInt32((ReadCol + 0.5) * Case.TargetWidth / GTestViewSize.X);
			const double Left = static_cast<double>(Bin) * Case.InputWidth / Case.TargetWidth;
			const double Right = static_cast<double>(Bin + 1) * Case.InputWidth / Case.TargetWidth;
			FLinearColor Expected(0, 0, 0, 0);
			for (int32 Col = FMath::FloorToInt32(Left); Col < FMath::Min(Case.InputWidth, FMath::CeilToInt32(Right)); ++Col)
			{
				const double Overlap = FMath::Max(0.0, FMath::Min(Right, Col + 1.0) - FMath::Max(Left, static_cast<double>(Col)));
				Expected += Signal(Col, 0) * static_cast<float>(Overlap / (Right - Left));
			}
			RunResampleScenario(Proxy, Signal, FIntPoint(ReadCol, 16), Actual, TEXT("StagedBoxArea"), Options);
			const FString Label = FString::Printf(TEXT("Box %d -> %d, output %d"), Case.InputWidth, Case.TargetWidth, ReadCol);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.R, Expected.R, 2e-4f);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.G, Expected.G, 2e-4f);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.B, Expected.B, 2e-4f);
			UTEST_EQUAL_TOLERANCE(*Label, Actual.A, Expected.A, 2e-4f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleSignedIntermediateTest, "Composite.UnitTests.ResamplePassSignedIntermediate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleSignedIntermediateTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;
	FResampleScenarioOptions Options;
	Options.InputViewSize = FIntPoint(128, 64);
	FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
	Proxy.TargetResolution = GTestViewSize;
	Proxy.DownsampleFilter = ECompositeResamplingFilter::BicubicCatmullRom;
	FLinearColor Actual;
	RunResampleScenario(Proxy, [](int32 X, int32 Y)
	{
		return FLinearColor(X == 61 && Y == 29 ? 8.0f : 0.0f, 0.0f, 0.0f, 0.2f);
	}, FIntPoint(32, 16), Actual, TEXT("SignedIntermediate"), Options);
	// Center is (64.5,32.5); each normalized Catmull-Rom weight at distance -3.5 is
	// K(-1.75)/2 = -0.01171875. Two negative lobes contribute positively. Clipping
	// between axes destroys this term, so a final-output clamp alone is essential.
	UTEST_EQUAL_TOLERANCE("Signed separable product", Actual.R, 8.0f * 0.01171875f * 0.01171875f, 1e-5f);
	RunResampleScenario(Proxy, [](int32, int32)
	{
		return FLinearColor(100000.0f, 0.3f, 0.4f, 0.2f);
	},
		FIntPoint(32, 16), Actual, TEXT("FP32Intermediate"), Options);
	UTEST_EQUAL_TOLERANCE("FP32 HDR is not narrowed to FP16", Actual.R, 100000.0f, 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleEmptyInputTest, "Composite.UnitTests.ResamplePassEmptyInput",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleEmptyInputTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;

	const FLinearColor Poison(0.25f, 0.5f, 0.75f, 0.5f);
	const FIntPoint Extent(16, 16);
	const FIntRect OutputRect(2, 3, 10, 11);
	for (const FIntPoint InputSize : { FIntPoint(0, 8), FIntPoint(8, 0), FIntPoint(0, 0) })
	{
		for (const bool bInvertedAlpha : { false, true })
		{
			FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
			bool bReturnedOverride = false;
			bool bReturnedInputWithoutOverride = false;
			TArray<FLinearColor> Pixels;
			Pixels.SetNumUninitialized(Extent.X * Extent.Y);
			FCompositeTestView TestView;
			DispatchAndWait(TestView.Get(),
				[&Proxy, &Pixels, &bReturnedOverride, &bReturnedInputWithoutOverride, InputSize, bInvertedAlpha, Poison, Extent, OutputRect](FRDGBuilder& GraphBuilder, const FSceneView& View)
				{
					const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(
						Extent, PF_A32B32G32R32F, FClearValueBinding::Black,
						TexCreate_ShaderResource | TexCreate_RenderTargetable);
					FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(Desc, TEXT("ResampleEmpty.Input"));
					FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(Desc, TEXT("ResampleEmpty.Output"));
					AddClearRenderTargetPass(GraphBuilder, InputTexture, Poison);
					AddClearRenderTargetPass(GraphBuilder, OutputTexture, Poison);

					FPassInputArray Inputs;
					FPassInput& Input = Inputs.GetInputs().AddDefaulted_GetRef();
					Input.Texture = FScreenPassTexture(InputTexture, FIntRect(FIntPoint(1, 1), FIntPoint(1, 1) + InputSize));
					Input.Metadata.bInvertedAlpha = bInvertedAlpha;
					Input.Metadata.Encoding = EEncoding::sRGB;
					FPassContext Context;
					Context.OutputViewRect = OutputRect;

					const FPassTexture PassThrough = Proxy.Add(GraphBuilder, View, Inputs, Context);
					bReturnedInputWithoutOverride = PassThrough.Texture == Input.Texture && PassThrough.Metadata == Input.Metadata;

					Inputs.OverrideOutput = FScreenPassRenderTarget(FScreenPassTexture(OutputTexture, OutputRect), ERenderTargetLoadAction::ELoad);
					const FPassTexture Result = Proxy.Add(GraphBuilder, View, Inputs, Context);
					bReturnedOverride = Result.Texture == Inputs.OverrideOutput && Result.Metadata == Input.Metadata;

					FResampleTestDownloadParameters* Parameters = GraphBuilder.AllocParameters<FResampleTestDownloadParameters>();
					Parameters->OutputTexture = OutputTexture;
					GraphBuilder.AddPass(RDG_EVENT_NAME("ResampleEmpty.Readback"), Parameters, ERDGPassFlags::Readback,
						[Parameters, &Pixels, Extent](FRHICommandListImmediate& RHICmdList)
						{
							uint32 Stride = 0;
							const void* Data = RHICmdList.LockTexture2D(Parameters->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
							for (int32 Row = 0; Row < Extent.Y; ++Row)
							{
								FMemory::Memcpy(Pixels.GetData() + Row * Extent.X, static_cast<const uint8*>(Data) + Row * Stride, Extent.X * sizeof(FLinearColor));
							}
							RHICmdList.UnlockTexture2D(Parameters->OutputTexture->GetRHI(), 0, false);
						});
				});

			const FString Label = FString::Printf(TEXT("Input %dx%d, inverted alpha %d"), InputSize.X, InputSize.Y, bInvertedAlpha);
			TestTrue(Label + TEXT(": returns override with metadata"), bReturnedOverride);
			TestTrue(Label + TEXT(": no override preserves input"), bReturnedInputWithoutOverride);
			const FLinearColor ClearColor(0.0f, 0.0f, 0.0f, bInvertedAlpha ? 1.0f : 0.0f);
			bool bCleared = true;
			bool bOutsideUntouched = true;
			for (int32 Row = 0; Row < Extent.Y; ++Row)
			{
				for (int32 Col = 0; Col < Extent.X; ++Col)
				{
					const FLinearColor& Pixel = Pixels[Row * Extent.X + Col];
					if (OutputRect.Contains(FIntPoint(Col, Row)))
					{
						bCleared &= Pixel.Equals(ClearColor, 1e-6f);
					}
					else
					{
						bOutsideUntouched &= Pixel.Equals(Poison, 1e-6f);
					}
				}
			}
			TestTrue(Label + TEXT(": output rectangle is transparent black"), bCleared);
			TestTrue(Label + TEXT(": pixels outside output rectangle are preserved"), bOutsideUntouched);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleDisplayGammaTest, "Composite.UnitTests.ResamplePassDisplayGamma",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleDisplayGammaTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
	Proxy.TargetResolution = FIntPoint(GTestViewSize.X / 2, GTestViewSize.Y);
	Proxy.DownsampleFilter = ECompositeResamplingFilter::Box;
	Proxy.UpsampleFilter = ECompositeResamplingFilter::Bilinear;
	FResampleScenarioOptions Options;
	Options.Encoding = EEncoding::Gamma;
	Options.DisplayGamma = 1.6f;
	for (const bool bInvertedAlpha : { false, true })
	{
		Options.bInvertedAlpha = bInvertedAlpha;
		for (const bool bLinearFiltering : { false, true })
		{
			Proxy.bFilterInLinearSpace = bLinearFiltering;
			FLinearColor Result;
			RunResampleScenario(Proxy, [](int32 Col, int32)
			{
				const float Value = Col % 2 == 0 ? 0.2f : 0.8f;
				return FLinearColor(Value, Value, Value, 0.4f);
			}, FIntPoint(32, 16), Result, TEXT("DisplayGamma"), Options);
			const float Expected = bLinearFiltering
				? FMath::Pow((FMath::Pow(0.2f, Options.DisplayGamma) + FMath::Pow(0.8f, Options.DisplayGamma)) * 0.5f, 1.0f / Options.DisplayGamma)
				: 0.5f;
			UTEST_EQUAL_TOLERANCE("Red follows display gamma", Result.R, Expected, 2e-3f);
			UTEST_EQUAL_TOLERANCE("Green follows display gamma", Result.G, Expected, 2e-3f);
			UTEST_EQUAL_TOLERANCE("Blue follows display gamma", Result.B, Expected, 2e-3f);
			UTEST_EQUAL_TOLERANCE("Gamma leaves alpha unchanged", Result.A, 0.4f, 2e-3f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleLargeIdentityTest, "Composite.UnitTests.ResamplePassLargeIdentity",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleLargeIdentityTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	const FIntPoint Size(7680, 4320);
	struct FIdentityCase
	{
		const TCHAR* Label;
		ECompositePassResampleMode Mode;
		bool bMatchAspectRatio;
		float ScalePercent;
	};
	const FIdentityCase Cases[] = {
		{ TEXT("Literal resolution"), ECompositePassResampleMode::Resolution, false, 100.0f },
		{ TEXT("Aspect-locked resolution"), ECompositePassResampleMode::Resolution, true, 100.0f },
		{ TEXT("Scale 100"), ECompositePassResampleMode::Scale, false, 100.0f },
		{ TEXT("Scale rounds to identity"), ECompositePassResampleMode::Scale, false, 99.9999f },
	};
	for (const FIdentityCase& Case : Cases)
	{
		FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
		Proxy.Mode = Case.Mode;
		Proxy.TargetResolution = FIntPoint(Size.X, Case.bMatchAspectRatio ? 1 : Size.Y);
		Proxy.bMatchAspectRatio = Case.bMatchAspectRatio;
		Proxy.ScalePercent = Case.ScalePercent;
		Proxy.DownsampleFilter = ECompositeResamplingFilter::BicubicBSpline;
		Proxy.UpsampleFilter = ECompositeResamplingFilter::BicubicBSpline;
		UTEST_EQUAL(Case.Label, Proxy.ResolveTargetSize(Size, Size), Size);

		// A differing or unknown input cannot use the allocation-budget exemption.
		const FIntPoint Limited = Proxy.ResolveTargetSize(Size, Size / 2);
		UTEST_TRUE("Real resize remains bounded", static_cast<int64>(Limited.X) * Limited.Y <= UCompositePassResample::MaxTargetPixels);
		const FIntPoint UnknownInput = Proxy.ResolveTargetSize(Size);
		UTEST_TRUE("Unknown input remains bounded", static_cast<int64>(UnknownInput.X) * UnknownInput.Y <= UCompositePassResample::MaxTargetPixels);

		bool bReturnedInput = false;
		FCompositeTestView TestView;
		DispatchAndWait(TestView.Get(), [&Proxy, Size, &bReturnedInput](FRDGBuilder& GraphBuilder, const FSceneView& View)
		{
			const FIntPoint Offset(3, 5);
			const FIntRect InputRect(Offset, Offset + Size);
			const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(
				Size + FIntPoint(8, 12), PF_FloatRGBA, FClearValueBinding::Black,
				TexCreate_ShaderResource | TexCreate_RenderTargetable);
			FRDGTextureRef Texture = GraphBuilder.CreateTexture(Desc, TEXT("ResampleLargeIdentity.Input"));
			AddClearRenderTargetPass(GraphBuilder, Texture);
			FPassInputArray Inputs;
			FPassInput& Input = Inputs.GetInputs().AddDefaulted_GetRef();
			Input.Texture = FScreenPassTexture(Texture, InputRect);
			Input.Metadata.Encoding = EEncoding::sRGB;
			Input.Metadata.bInvertedAlpha = true;
			FPassContext Context;
			Context.OutputViewRect = FIntRect(FIntPoint::ZeroValue, Size);

			// No override: assert the actual Add path returns the source, not a rendered copy.
			// No texture is extracted/read back, so RDG can cull the large clear/allocation.
			const FPassTexture Result = Proxy.Add(GraphBuilder, View, Inputs, Context);
			bReturnedInput = Result.Texture.Texture == Texture && Result.Texture.ViewRect == InputRect
				&& Result.Metadata == Input.Metadata;
		});
		UTEST_TRUE(Case.Label, bReturnedInput);
	}
	// A target above both endpoints is clamped to the larger of them, so an oversized request resolves
	// to the output rather than to a budget-limited degrade. Size here is above MaxTargetPixels, which
	// is allowed only because such a request allocates nothing -- so assert that directly rather than
	// trusting the argument: the resolved size, and then that Add really does hand back the source.
	// The budget still governs a target genuinely below the output; FCompositeResampleRuntimeLimitsTest
	// and the differing-input cases above cover that.
	FCompositePassResampleProxy Oversized(GetDefaultInputDeclArray());
	Oversized.TargetResolution = FIntPoint(MAX_int32, MAX_int32);
	UTEST_EQUAL("An oversized target is clamped to the output", Oversized.ResolveTargetSize(Size, Size), Size);

	bool bOversizedReturnedInput = false;
	FCompositeTestView OversizedView;
	DispatchAndWait(OversizedView.Get(), [&Oversized, Size, &bOversizedReturnedInput](FRDGBuilder& GraphBuilder, const FSceneView& View)
	{
		const FIntRect InputRect(FIntPoint::ZeroValue, Size);
		const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(
			Size, PF_FloatRGBA, FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_RenderTargetable);
		FRDGTextureRef Texture = GraphBuilder.CreateTexture(Desc, TEXT("ResampleOversized.Input"));
		AddClearRenderTargetPass(GraphBuilder, Texture);

		FPassInputArray Inputs;
		FPassInput& Input = Inputs.GetInputs().AddDefaulted_GetRef();
		Input.Texture = FScreenPassTexture(Texture, InputRect);

		FPassContext Context;
		Context.OutputViewRect = InputRect;

		const FPassTexture Result = Oversized.Add(GraphBuilder, View, Inputs, Context);
		bOversizedReturnedInput = Result.Texture.Texture == Texture && Result.Texture.ViewRect == InputRect;
	});
	UTEST_TRUE("An oversized target allocates nothing, which is what exempts it from the budget",
		bOversizedReturnedInput);

	return true;
}

// An output below the requested target. The default target is 1920x1080, so this is the
// out-of-the-box configuration for any viewport or render resolution under 1080p.
//
// Resolving to the output -- and so doing nothing -- is the intended answer rather than a missing
// feature: the image is already below the resolution being asked for, so there is no detail left to
// discard. Round-tripping up to the target and back would only apply the two filters, through an
// intermediate larger than either endpoint.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleSmallOutputTest, "Composite.UnitTests.ResamplePassSmallOutput",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleSmallOutputTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;

	const FIntPoint SmallOutput(320, 240);

	FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Mode = ECompositePassResampleMode::Resolution;
	Proxy.TargetResolution = FIntPoint(1920, 1080);
	UTEST_EQUAL("A target above the output resolves to the output",
		Proxy.ResolveTargetSize(SmallOutput, SmallOutput), SmallOutput);

	// Per axis, so a target exceeding the output on one axis still degrades the other.
	Proxy.TargetResolution = FIntPoint(640, 1080);
	UTEST_EQUAL("Clamping is per axis",
		Proxy.ResolveTargetSize(FIntPoint(1920, 240), FIntPoint(1920, 240)), FIntPoint(640, 240));

	// The ceiling is the larger endpoint, not the output: a target between the two is the intermediate
	// resolution of a real two-stage reduction, so it must survive untouched. ResamplePassExtremeReduction
	// depends on exactly this -- 1920 to 239 to a 64-wide output -- and a clamp to the output would
	// silently turn its first stage into a no-op.
	Proxy.TargetResolution = FIntPoint(239, 32);
	UTEST_EQUAL("A target between input and output is left alone",
		Proxy.ResolveTargetSize(FIntPoint(64, 32), FIntPoint(1920, 32)), FIntPoint(239, 32));

	// Scale mode reaches the same ceiling through the output percentage.
	Proxy.Mode = ECompositePassResampleMode::Scale;
	Proxy.ScalePercent = UCompositePassResample::MaxScalePercent;
	UTEST_EQUAL("Scale past both endpoints resolves to the output",
		Proxy.ResolveTargetSize(SmallOutput, SmallOutput), SmallOutput);

	// Nothing is drawn either -- not even a full-resolution copy.
	Proxy.Mode = ECompositePassResampleMode::Resolution;
	Proxy.TargetResolution = FIntPoint(1920, 1080);

	bool bReturnedInput = false;
	FCompositeTestView TestView;
	DispatchAndWait(TestView.Get(), [&Proxy, SmallOutput, &bReturnedInput](FRDGBuilder& GraphBuilder, const FSceneView& View)
	{
		const FIntRect InputRect(FIntPoint::ZeroValue, SmallOutput);
		const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(
			SmallOutput, PF_FloatRGBA, FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_RenderTargetable);
		FRDGTextureRef Texture = GraphBuilder.CreateTexture(Desc, TEXT("ResampleSmallOutput.Input"));
		AddClearRenderTargetPass(GraphBuilder, Texture);

		FPassInputArray Inputs;
		FPassInput& Input = Inputs.GetInputs().AddDefaulted_GetRef();
		Input.Texture = FScreenPassTexture(Texture, InputRect);

		FPassContext Context;
		Context.OutputViewRect = InputRect;

		// No override output, so a pass-through can hand back the source rather than a copy.
		const FPassTexture Result = Proxy.Add(GraphBuilder, View, Inputs, Context);
		bReturnedInput = Result.Texture.Texture == Texture && Result.Texture.ViewRect == InputRect;
	});
	UTEST_TRUE("An output below the target renders no passes at all", bReturnedInput);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleStagingTest, "Composite.UnitTests.ResamplePassStaging",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCompositeResampleStagingTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using EFilter = ECompositeResamplingFilter;
	UTEST_EQUAL("Box reduces before the expensive intermediate",
		FCompositePassResampleProxy::GetNextAxisSize(1920, 239, EFilter::Box), 478);
	UTEST_EQUAL("Box reduces 4K before the expensive intermediate",
		FCompositePassResampleProxy::GetNextAxisSize(3840, 479, EFilter::Box), 958);
	UTEST_EQUAL("Box keeps exact 8x reductions single-stage",
		FCompositePassResampleProxy::GetNextAxisSize(1920, 240, EFilter::Box), 240);
	UTEST_EQUAL("Point does not stage",
		FCompositePassResampleProxy::GetNextAxisSize(1920, 239, EFilter::Point), 239);
	for (const EFilter Filter : { EFilter::Bilinear, EFilter::BicubicCatmullRom, EFilter::BicubicBSpline, EFilter::Lanczos3 })
	{
		UTEST_EQUAL("Other filter schedules are unchanged",
			FCompositePassResampleProxy::GetNextAxisSize(1920, 239, Filter), 1912);
	}
	for (const int32 Input : { 1, 64, 650, 1920, 2017, 16384, MAX_int32 })
	{
		for (const int32 Target : { 1, 2, 27, 239, 1920, 16384, MAX_int32 })
		{
			int32 Running = Input;
			int32 Steps = 0;
			while (Running != Target)
			{
				const int32 Next = FCompositePassResampleProxy::GetNextAxisSize(Running, Target, EFilter::Box);
				UTEST_TRUE("Positive target-aligned extent", Next > 0 && Next % Target == 0);
				if (Running > Target)
				{
					UTEST_TRUE("Each reduction makes progress without skipping the goal", Next >= Target && Next < Running);
					UTEST_TRUE("Each reduction fits shader support", static_cast<int64>(Next) * 8 >= Running);
					// Smallest target multiple whose reduction fits the tap budget.
					UTEST_TRUE("No avoidable oversized Box stage", static_cast<int64>(Next - Target) * 8 < Running);
				}
				else
				{
					UTEST_EQUAL("Magnification stays single-stage", Next, Target);
				}
				Running = Next;
				UTEST_TRUE("Finite plan", ++Steps <= 16);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResamplePremultipliedAlphaTest, "Composite.UnitTests.ResamplePassPremultipliedAlpha",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResamplePremultipliedAlphaTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	for (const ECompositeResamplingFilter Filter : { ECompositeResamplingFilter::BicubicCatmullRom, ECompositeResamplingFilter::Lanczos3 })
	{
		for (const bool bInverted : { false, true })
		{
			for (const float Opacity : { 1.0f, 0.5f })
			{
				FResampleScenarioOptions Options;
				Options.InputViewSize = GTestViewSize / 2;
				Options.InputViewOffset = FIntPoint(3, 5);
				Options.InputPadding = FIntPoint(4, 6);
				Options.bInvertedAlpha = bInverted;
				FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
				Proxy.Mode = ECompositePassResampleMode::Resolution;
				Proxy.TargetResolution = Options.InputViewSize;
				Proxy.UpsampleFilter = Filter;

				FLinearColor Result;
				RunResampleScenario(Proxy,
					[Opacity](int32 Col, int32)
					{
						return Col >= GTestViewSize.X / 4
							? FLinearColor(0.5f * Opacity, 2.0f * Opacity, 4.0f * Opacity, Opacity)
							: FLinearColor(0, 0, 0, 0);
					},
					FIntPoint(GTestViewSize.X / 2 + 1, GTestViewSize.Y / 2),
					Result, TEXT("Premultiplied edge"), Options);

				// Constant foreground color composited over a matching background must have no fringe.
				UTEST_EQUAL_TOLERANCE("Gray foreground survives opacity clamping", Result.R + 0.5f * (1.0f - Result.A), 0.5f, 2e-3f);
				UTEST_EQUAL_TOLERANCE("HDR green survives opacity clamping", Result.G + 2.0f * (1.0f - Result.A), 2.0f, 2e-3f);
				UTEST_EQUAL_TOLERANCE("HDR blue survives opacity clamping", Result.B + 4.0f * (1.0f - Result.A), 4.0f, 2e-3f);
				UTEST_TRUE("Filtered alpha remains valid", Result.A >= Opacity && Result.A <= 1.0f);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleAdditiveTest, "Composite.UnitTests.ResamplePassAdditive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleAdditiveTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;
	for (const bool bInverted : { false, true })
	{
		FResampleScenarioOptions Options;
		Options.bInvertedAlpha = bInverted;
		FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
		Proxy.Mode = ECompositePassResampleMode::Resolution;
		Proxy.TargetResolution = GTestViewSize / 2;
		Proxy.DownsampleFilter = ECompositeResamplingFilter::BicubicCatmullRom;
		Proxy.UpsampleFilter = ECompositeResamplingFilter::Lanczos3;
		FLinearColor Result;
		RunResampleScenario(Proxy,
			[](int32, int32)
			{
				return FLinearColor(2.0f, 0.5f, 4.0f, 0.0f);
			},
			GTestViewSize / 2, Result, TEXT("Additive HDR"), Options);
		UTEST_EQUAL_TOLERANCE("Zero-alpha additive red", Result.R, 2.0f, 2e-3f);
		UTEST_EQUAL_TOLERANCE("Zero-alpha additive green", Result.G, 0.5f, 2e-3f);
		UTEST_EQUAL_TOLERANCE("Zero-alpha additive blue", Result.B, 4.0f, 2e-3f);
		UTEST_EQUAL_TOLERANCE("Zero-alpha remains transparent", Result.A, 0.0f, 2e-3f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleAdditiveEdgeTest, "Composite.UnitTests.ResamplePassAdditiveEdge",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleAdditiveEdgeTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;
	for (const ECompositeResamplingFilter Filter : { ECompositeResamplingFilter::BicubicCatmullRom, ECompositeResamplingFilter::Lanczos3 })
	{
		for (const bool bInverted : { false, true })
		{
			for (const bool bVerticalEdge : { false, true })
			{
				for (const EPixelFormat InputFormat : { PF_FloatRGBA, PF_A32B32G32R32F })
				{
					for (const float Opacity : { 0.5f, 1.0f })
					{
						FResampleScenarioOptions Options;
						Options.InputViewSize = GTestViewSize / 2;
						Options.InputViewOffset = FIntPoint(3, 5);
						Options.InputPadding = FIntPoint(4, 6);
						Options.bInvertedAlpha = bInverted;
						Options.InputFormat = InputFormat;
						FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
						Proxy.Mode = ECompositePassResampleMode::Resolution;
						Proxy.TargetResolution = Options.InputViewSize;
						Proxy.UpsampleFilter = Filter;

						// This texel falls in the negative alpha lobe on the transparent side of the edge.
						const FIntPoint ReadTexel = GTestViewSize / 2 - (bVerticalEdge ? FIntPoint(0, 2) : FIntPoint(2, 0));
						FLinearColor Result;
						RunResampleScenario(Proxy,
							[bVerticalEdge, Opacity](int32 Col, int32 Row)
							{
								const bool bOpaqueSide = bVerticalEdge ? Row >= GTestViewSize.Y / 4 : Col >= GTestViewSize.X / 4;
								return FLinearColor(2.0f, 0.5f, 4.0f, bOpaqueSide ? Opacity : 0.0f);
							},
							ReadTexel, Result, TEXT("Additive alpha edge"), Options);

						const FString Label = FString::Printf(TEXT("Filter %d inverted %d vertical %d format %d opacity %.1f"),
							static_cast<int32>(Filter), bInverted, bVerticalEdge, static_cast<int32>(InputFormat), Opacity);
						TestTrue(Label + TEXT(" preserves additive red"), FMath::IsNearlyEqual(Result.R, 2.0f, 2e-3f));
						TestTrue(Label + TEXT(" preserves additive green"), FMath::IsNearlyEqual(Result.G, 0.5f, 2e-3f));
						TestTrue(Label + TEXT(" preserves additive blue"), FMath::IsNearlyEqual(Result.B, 4.0f, 2e-3f));
						TestTrue(Label + TEXT(" clamps alpha to zero"), FMath::IsNearlyZero(Result.A, 2e-3f));
					}
				}
			}
		}
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeResampleHDRPrecisionTest, "Composite.UnitTests.ResamplePassHDRPrecision",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeResampleHDRPrecisionTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Resample;

	struct FPrecisionCase
	{
		EPixelFormat Format;
		EEncoding Encoding;
		float Red;
	};
	const FPrecisionCase Cases[] =
	{
		{PF_A32B32G32R32F, EEncoding::Linear, 100000.0f},
		// Decodes to about 25,000 (gamma 2.2) and 55,000 (sRGB): large, but within FP16 intermediates.
		{PF_FloatRGBA, EEncoding::Gamma, 100.0f},
		{PF_FloatRGBA, EEncoding::sRGB, 100.0f},
		{PF_A32B32G32R32F, EEncoding::sRGB, 200.0f},
	};
	for (const FPrecisionCase& Case : Cases)
	{
		for (int32 FilterIndex = 0; FilterIndex < static_cast<int32>(ECompositeResamplingFilter::Count); ++FilterIndex)
		{
			FCompositePassResampleProxy Proxy(GetDefaultInputDeclArray());
			// Exceeds the single-stage reduction bound and exercises reconstruction on both axes.
			Proxy.TargetResolution = FIntPoint(2, 2);
			Proxy.DownsampleFilter = static_cast<ECompositeResamplingFilter>(FilterIndex);
			Proxy.UpsampleFilter = Proxy.DownsampleFilter;
			for (const bool bLinearFiltering : {false, true})
			{
				Proxy.bFilterInLinearSpace = bLinearFiltering;
				for (const bool bOverride : {false, true})
				{
					for (const bool bInverted : {false, true})
					{
						FResampleScenarioOptions Options;
						Options.InputFormat = Case.Format;
						Options.Encoding = Case.Encoding;
						Options.DisplayGamma = 2.2f;
						Options.bOverrideOutput = bOverride;
						Options.bInvertedAlpha = bInverted;
						const FLinearColor Expected(Case.Red, 0.25f, 1.0f, 0.5f);
						FLinearColor Actual;
						EPixelFormat OutputFormat = PF_Unknown;
						RunResampleScenario(Proxy, [Expected](int32 X, int32 Y) { return Expected; },
							FIntPoint(32, 16), Actual, TEXT("HDRPrecision"), Options, &OutputFormat);
						const FString Label = FString::Printf(TEXT("format=%u encoding=%u red=%.0f filter=%d linear=%d override=%d inverted=%d"),
							static_cast<uint32>(Case.Format), static_cast<uint32>(Case.Encoding), Case.Red,
							FilterIndex, bLinearFiltering, bOverride, bInverted) + FString::Printf(TEXT(" actual=(%.6f,%.6f,%.6f,%.6f)"), Actual.R, Actual.G, Actual.B, Actual.A);
						// Several FP16 filtering stages accumulate quantization.
						const float Tolerance = Case.Format == PF_FloatRGBA ? 5e-3f : 2e-3f;
						const EPixelFormat ExpectedFormat = bOverride ? PF_A32B32G32R32F : Case.Format;
						TestTrue(Label + TEXT(" output precision"), OutputFormat == ExpectedFormat);
						TestTrue(Label + TEXT(" finite HDR red is preserved"), FMath::IsFinite(Actual.R)
							&& FMath::Abs(Actual.R - Expected.R) <= FMath::Abs(Expected.R) * Tolerance);
						TestTrue(Label + TEXT(" green is preserved"), FMath::IsFinite(Actual.G) && FMath::Abs(Actual.G - Expected.G) <= Tolerance);
						TestTrue(Label + TEXT(" blue is preserved"), FMath::IsFinite(Actual.B) && FMath::Abs(Actual.B - Expected.B) <= Tolerance);
						TestTrue(Label + TEXT(" alpha is preserved"), FMath::IsFinite(Actual.A) && FMath::Abs(Actual.A - Expected.A) <= 2e-3f);
					}
				}
			}
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

} // namespace UE::Composite::Tests

