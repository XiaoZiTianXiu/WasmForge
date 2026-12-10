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
#include "Passes/CompositePassBlur.h"
#include "RHI.h"
#include "RHICommandList.h"
#include "RenderGraphBuilder.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterMacros.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/CompositeTestHelpers.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace UE::Composite::Tests
{

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_SHADER_PARAMETER_STRUCT(FBlurTestUploadParameters, )
	RDG_TEXTURE_ACCESS(InputTexture, ERHIAccess::CopyDest)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FBlurTestDownloadParameters, )
	RDG_TEXTURE_ACCESS(OutputTexture, ERHIAccess::CopySrc)
END_SHADER_PARAMETER_STRUCT()

namespace Blur  // unique name prevents symbol collision in unity builds
{

struct FBlurScenario
{
	const TCHAR* Label;
	FLinearColor  Input;
	FIntPoint     Radius;
	bool          bAlphaOnly;
};

static const FBlurScenario GScenarios[] =
{
	// Uniform inputs: blurring any constant field returns the same constant.
	{ TEXT("UniformSmallRadius"),      { 0.5f, 0.3f, 0.7f, 0.8f }, { 4,  4  }, false },
	{ TEXT("UniformLargeRadius"),      { 0.2f, 0.6f, 0.4f, 1.0f }, { 16, 16 }, false },
	{ TEXT("AlphaOnlyUniform"),        { 0.8f, 0.4f, 0.2f, 0.6f }, { 8,  8  }, true  },
	{ TEXT("UniformAsymmetricRadius"), { 0.3f, 0.7f, 0.5f, 0.9f }, { 8,  2  }, false },
};

}  // namespace Blur

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurPassTest, "Composite.UnitTests.BlurPass",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurPassTest::RunTest(const FString& Parameter)
{
	UCompositePassBlur* Pass = NewObject<UCompositePassBlur>();
	Pass->RadiusXY = FIntPoint(1, 1);
	UTEST_TRUE("Radius one is a nonidentity blur", Pass->GetIsActive());
	Pass->RadiusXY = FIntPoint(0, 0);
	UTEST_FALSE("Zero radii are inactive", Pass->GetIsActive());

	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Blur;

	const int32 NumScenarios = UE_ARRAY_COUNT(GScenarios);

	TArray<FLinearColor> ResultRDG;
	ResultRDG.SetNumZeroed(NumScenarios);

	TArray<FCompositePassBlurProxy> Proxies;
	Proxies.Reserve(NumScenarios);
	for (int32 Index = 0; Index < NumScenarios; ++Index)
	{
		const FBlurScenario& S = GScenarios[Index];
		FCompositePassBlurProxy Proxy(GetDefaultInputDeclArray());
		Proxy.Radius     = S.Radius;
		Proxy.bAlphaOnly = S.bAlphaOnly;
		Proxies.Emplace(MoveTemp(Proxy));
	}

	FCompositeTestView TestView;
	DispatchAndWait(TestView.Get(),
		[&ResultRDG, NumScenarios, Proxies = MoveTemp(Proxies)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
		{
			const FIntRect PixelRect(0, 0, GTestViewSize.X, GTestViewSize.Y);

			for (int32 Index = 0; Index < NumScenarios; ++Index)
			{
				const FBlurScenario& S = GScenarios[Index];

				const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black, ETextureCreateFlags::None);
				FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("BlurTest.Input"));

				const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable);
				FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("BlurTest.Output"));

				{
					FBlurTestUploadParameters* Params = GraphBuilder.AllocParameters<FBlurTestUploadParameters>();
					Params->InputTexture = InputTexture;

					const FLinearColor PixelValue = S.Input;
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("BlurTest.Upload[%d]", Index), Params,
						ERDGPassFlags::Readback,
						[PixelValue, Params](FRHICommandListImmediate& RHICmdList)
						{
							uint32 Stride = 0;
							void* Data = RHICmdList.LockTexture2D(Params->InputTexture->GetRHI(), 0, RLM_WriteOnly, Stride, false);
							for (int32 Row = 0; Row < GTestViewSize.Y; ++Row)
							{
								FLinearColor* RowPtr = reinterpret_cast<FLinearColor*>(static_cast<uint8*>(Data) + Row * Stride);
								for (int32 Col = 0; Col < GTestViewSize.X; ++Col)
								{
									RowPtr[Col] = PixelValue;
								}
							}
							RHICmdList.UnlockTexture2D(Params->InputTexture->GetRHI(), 0, false);
						});
				}

				FPassInputArray Inputs;
				{
					FPassInput& In = Inputs.GetInputs().AddDefaulted_GetRef();
					In.Texture         = FScreenPassTexture{ InputTexture, PixelRect };
					In.Metadata.Filter = SF_Point;
				}
				Inputs.OverrideOutput = FScreenPassRenderTarget{
					FScreenPassTexture{ OutputTexture, PixelRect }, ERenderTargetLoadAction::ENoAction };

				FPassContext PassContext;
				PassContext.OutputViewRect = PixelRect;

				Proxies[Index].Add(GraphBuilder, View, Inputs, PassContext);

				{
					FBlurTestDownloadParameters* Params = GraphBuilder.AllocParameters<FBlurTestDownloadParameters>();
					Params->OutputTexture = OutputTexture;

					FLinearColor* ResultPtr = &ResultRDG[Index];
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("BlurTest.Download[%d]", Index), Params,
						ERDGPassFlags::Readback,
						[ResultPtr, Params](FRHICommandListImmediate& RHICmdList)
						{
							uint32 Stride = 0;
							const void* Data = RHICmdList.LockTexture2D(Params->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
							const FLinearColor* RowPtr = reinterpret_cast<const FLinearColor*>(
								static_cast<const uint8*>(Data) + (GTestViewSize.Y / 2) * Stride);
							FMemory::Memcpy(ResultPtr, &RowPtr[GTestViewSize.X / 2], sizeof(FLinearColor));
							RHICmdList.UnlockTexture2D(Params->OutputTexture->GetRHI(), 0, false);
						});
				}
			}
		});

	// Blur uses bilinear multi-tap sampling across two separable passes, accumulating
	// more floating-point rounding than single-operation passes. 5e-4 is still tight
	// enough to catch shader errors while tolerating hardware summation noise.
	constexpr float Tolerance = 5e-4f;
	for (int32 Index = 0; Index < NumScenarios; ++Index)
	{
		const FBlurScenario& S = GScenarios[Index];
		const FLinearColor& Expected = S.Input;
		const FLinearColor& Actual  = ResultRDG[Index];

		UTEST_EQUAL_TOLERANCE(S.Label, Actual.R, Expected.R, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.G, Expected.G, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.B, Expected.B, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.A, Expected.A, Tolerance);
	}

	return true;
}

// Input: left half (cols 0-31) = black (0,0,0,0), right half (cols 32-63) = white (1,1,1,1).
// After blurring with radius 4, we assert three properties without recreating the kernel:
//   1. Far-field: col 0 stays 0, col 63 stays 1  (blur does not reach 31 pixels away).
//   2. Boundary: col 31 and col 32 are strictly blurred -- neither 0 nor 1.
//   3. Symmetry: value(col 31) + value(col 32) == 1  (gray at the step edge).

// Resizing must interpolate decoded source RGB and unencoded alpha, at zero and positive radii.
namespace Blur
{
static FLinearColor RunResizeScenario(
	FIntPoint OutputSize,
	FIntPoint Radius,
	bool bRows,
	bool bLinear,
	bool bPadded,
	bool bInverted,
	bool bAlphaOnly,
	UE::CompositeCore::EEncoding Encoding,
	FIntPoint ReadTexel,
	EPixelFormat InputFormat = PF_A32B32G32R32F,
	float DisplayGamma = GTestDisplayGamma)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;

	constexpr float Dark = 0.2f;
	constexpr float Bright = 0.8f;

	FCompositePassBlurProxy Proxy(GetDefaultInputDeclArray());
	Proxy.Radius = Radius;
	Proxy.bFilterInLinearSpace = bLinear;
	Proxy.bAlphaOnly = bAlphaOnly;

	FLinearColor Result = FLinearColor::Black;
	FCompositeTestView TestView(DisplayGamma);
	DispatchAndWait(TestView.Get(),
		[&Result, OutputSize, bRows, bPadded, bInverted, Encoding, ReadTexel, InputFormat,
			Proxy = MoveTemp(Proxy)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
		{
			const FIntPoint Offset = bPadded ? FIntPoint(3, 5) : FIntPoint::ZeroValue;
			const FIntPoint InputExtent = GTestViewSize + Offset * 2;
			const FIntRect InputRect(Offset, Offset + GTestViewSize);
			const FIntRect OutputRect(FIntPoint::ZeroValue, OutputSize);

			const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
				InputExtent, InputFormat, FClearValueBinding::Black, ETextureCreateFlags::None);
			FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("BlurResizeTest.Input"));

			const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
				OutputSize, PF_A32B32G32R32F, FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable);
			FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("BlurResizeTest.Output"));

			{
				FBlurTestUploadParameters* Params = GraphBuilder.AllocParameters<FBlurTestUploadParameters>();
				Params->InputTexture = InputTexture;

				GraphBuilder.AddPass(
					RDG_EVENT_NAME("BlurResizeTest.Upload"), Params, ERDGPassFlags::Readback,
					[Params, InputExtent, InputRect, Offset, bRows, bInverted, InputFormat](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						void* Data = RHICmdList.LockTexture2D(Params->InputTexture->GetRHI(), 0, RLM_WriteOnly, Stride, false);
						for (int32 Row = 0; Row < InputExtent.Y; ++Row)
						{
							uint8* RowPtr = static_cast<uint8*>(Data) + Row * Stride;
							for (int32 Col = 0; Col < InputExtent.X; ++Col)
							{
								const int32 Axis = bRows ? Row - Offset.Y : Col - Offset.X;
								const float Value = Axis % 2 == 0 ? Dark : Bright;
								FLinearColor Color = InputRect.Contains(FIntPoint(Col, Row))
									? FLinearColor(Value, Value, Value, Value) : FLinearColor(10, 10, 10, 0.95f);
								Color.A = bInverted ? 1.0f - Color.A : Color.A;
								if (InputFormat == PF_FloatRGBA)
								{
									reinterpret_cast<FFloat16Color*>(RowPtr)[Col] = FFloat16Color(Color);
								}
								else
								{
									reinterpret_cast<FLinearColor*>(RowPtr)[Col] = Color;
								}
							}
						}
						RHICmdList.UnlockTexture2D(Params->InputTexture->GetRHI(), 0, false);
					});
			}

			FPassInputArray Inputs;
			{
				FPassInput& In = Inputs.GetInputs().AddDefaulted_GetRef();
				In.Texture = FScreenPassTexture{ InputTexture, InputRect };
				In.Metadata.Filter = SF_Bilinear;

				// Non-linear, so the pass has something to decode. That is the condition that used to
				// force the point sampler onto this resample.
				In.Metadata.Encoding = Encoding;
				In.Metadata.bInvertedAlpha = bInverted;
			}
			Inputs.OverrideOutput = FScreenPassRenderTarget{
				FScreenPassTexture{ OutputTexture, OutputRect }, ERenderTargetLoadAction::ENoAction };

			FPassContext PassContext;
			PassContext.OutputViewRect = OutputRect;

			Proxy.Add(GraphBuilder, View, Inputs, PassContext);

			{
				FBlurTestDownloadParameters* Params = GraphBuilder.AllocParameters<FBlurTestDownloadParameters>();
				Params->OutputTexture = OutputTexture;

				FLinearColor* ResultPtr = &Result;
				GraphBuilder.AddPass(
					RDG_EVENT_NAME("BlurResizeTest.Download"), Params, ERDGPassFlags::Readback,
					[ResultPtr, Params, ReadTexel, bInverted](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						const void* Data = RHICmdList.LockTexture2D(Params->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
						const FLinearColor* RowPtr = reinterpret_cast<const FLinearColor*>(
							static_cast<const uint8*>(Data) + ReadTexel.Y * Stride);
						FMemory::Memcpy(ResultPtr, &RowPtr[ReadTexel.X], sizeof(FLinearColor));
						ResultPtr->A = bInverted ? 1.0f - ResultPtr->A : ResultPtr->A;
						RHICmdList.UnlockTexture2D(Params->OutputTexture->GetRHI(), 0, false);
					});
			}
		});

	return Result;
}
} // namespace Blur

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurResizeSamplerTest, "Composite.UnitTests.BlurPassResize",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurResizeSamplerTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;
	const FIntPoint OutputSize(GTestViewSize.X, GTestViewSize.Y / 2);
	for (bool bPadded : { false, true })
	{
		for (bool bInverted : { false, true })
		{
			const FLinearColor Result = Blur::RunResizeScenario(OutputSize, FIntPoint(4, 0), true,
				true, bPadded, bInverted, false, EEncoding::sRGB, OutputSize / 2);
			// Independent sRGB reference: Encode((Decode(0.2) + Decode(0.8)) / 2).
			UTEST_EQUAL_TOLERANCE("Zero-radius resize interpolates linear light", Result.R, 0.59993083f, 2e-3f);
			UTEST_EQUAL_TOLERANCE("Zero-radius resize interpolates alpha", Result.A, 0.5f, 2e-3f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurResizePositiveRadiusTest, "Composite.UnitTests.BlurPassResizePositiveRadius",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurResizePositiveRadiusTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;
	const FIntPoint OutputSize(GTestViewSize.X / 2, GTestViewSize.Y);
	for (bool bLinear : { false, true })
	{
		for (bool bPadded : { false, true })
		{
			for (bool bInverted : { false, true })
			{
				for (bool bAlphaOnly : { false, true })
				{
					const FLinearColor Result = Blur::RunResizeScenario(OutputSize, FIntPoint(0, 2), false,
						bLinear, bPadded, bInverted, bAlphaOnly, EEncoding::sRGB, OutputSize / 2);
					UTEST_EQUAL_TOLERANCE("Color-space toggle preserves resized alpha", Result.A, 0.5f, 2e-3f);
					UTEST_EQUAL_TOLERANCE("Positive-radius resize reconstructs RGB", Result.R,
						bLinear && !bAlphaOnly ? 0.59993083f : 0.5f, 2e-3f);
				}
			}
		}
	}
	const FLinearColor Gamma = Blur::RunResizeScenario(OutputSize, FIntPoint(2, 2), false,
		true, true, true, false, EEncoding::Gamma, OutputSize / 2);
	const float GammaMean = FMath::Pow((FMath::Pow(0.2f, 2.2f) + FMath::Pow(0.8f, 2.2f)) * 0.5f, 1.0f / 2.2f);
	UTEST_EQUAL_TOLERANCE("Two axes preserve gamma reconstruction", Gamma.R, GammaMean, 2e-3f);
	UTEST_EQUAL_TOLERANCE("Two axes preserve alpha reconstruction", Gamma.A, 0.5f, 2e-3f);
	const FIntPoint Enlarged(GTestViewSize.X * 2, GTestViewSize.Y);
	const FLinearColor Edge = Blur::RunResizeScenario(Enlarged, FIntPoint(0, 2), false,
		true, true, true, false, EEncoding::sRGB, FIntPoint(0, 0));
	UTEST_EQUAL_TOLERANCE("Reconstruction clamps each tap to input view", Edge.R, 0.2f, 2e-3f);
	UTEST_EQUAL_TOLERANCE("Reconstruction clamps alpha at the view edge", Edge.A, 0.2f, 2e-3f);
	const FLinearColor Magnified = Blur::RunResizeScenario(Enlarged, FIntPoint(0, 2), false,
		true, true, true, false, EEncoding::sRGB, Enlarged / 2);
	// Here source x=31.75: 25% of odd/bright column 31, 75% of even/dark column 32.
	UTEST_EQUAL_TOLERANCE("Magnification reconstructs alpha", Magnified.A, 0.35f, 2e-3f);
	const float MagnifiedLinear = 0.25f * FMath::Pow((0.8f + 0.055f) / 1.055f, 2.4f)
		+ 0.75f * FMath::Pow((0.2f + 0.055f) / 1.055f, 2.4f);
	UTEST_EQUAL_TOLERANCE("Magnification reconstructs decoded RGB", Magnified.R,
		1.055f * FMath::Pow(MagnifiedLinear, 1.0f / 2.4f) - 0.055f, 2e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurStepPassTest, "Composite.UnitTests.BlurPassStep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurStepPassTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;

	// Read back 4 columns from a single blurred step-function texture.
	// Index: 0=far-field black (col 0), 1=boundary black (col 31),
	//        2=boundary white (col 32), 3=far-field white (col 63).
	static constexpr int32 ReadCols[4] = { 0, 31, 32, 63 };
	static constexpr int32 BlurRadius  = 4;

	TArray<FLinearColor> ResultRDG;
	ResultRDG.SetNumZeroed(4);

	FCompositePassBlurProxy BlurProxy(GetDefaultInputDeclArray());
	BlurProxy.Radius     = FIntPoint(BlurRadius, BlurRadius);
	BlurProxy.bAlphaOnly = false;

	FCompositeTestView TestView;
	DispatchAndWait(TestView.Get(),
		[&ResultRDG, Proxy = MoveTemp(BlurProxy)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
		{
			const FIntRect PixelRect(0, 0, GTestViewSize.X, GTestViewSize.Y);
			const int32 CenterRow = GTestViewSize.Y / 2;

			const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
				GTestViewSize, PF_A32B32G32R32F,
				FClearValueBinding::Black, ETextureCreateFlags::None);
			FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("BlurStepTest.Input"));

			const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
				GTestViewSize, PF_A32B32G32R32F,
				FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable);
			FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("BlurStepTest.Output"));

			// Upload: left half (cols 0-31) = black, right half (cols 32-63) = white.
			{
				FBlurTestUploadParameters* Params = GraphBuilder.AllocParameters<FBlurTestUploadParameters>();
				Params->InputTexture = InputTexture;

				GraphBuilder.AddPass(
					RDG_EVENT_NAME("BlurStepTest.Upload"), Params,
					ERDGPassFlags::Readback,
					[Params](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						void* Data = RHICmdList.LockTexture2D(Params->InputTexture->GetRHI(), 0, RLM_WriteOnly, Stride, false);
						for (int32 Row = 0; Row < GTestViewSize.Y; ++Row)
						{
							FLinearColor* RowPtr = reinterpret_cast<FLinearColor*>(static_cast<uint8*>(Data) + Row * Stride);
							for (int32 Col = 0; Col < GTestViewSize.X; ++Col)
							{
								RowPtr[Col] = (Col < GTestViewSize.X / 2)
									? FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)
									: FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
							}
						}
						RHICmdList.UnlockTexture2D(Params->InputTexture->GetRHI(), 0, false);
					});
			}

			FPassInputArray Inputs;
			{
				FPassInput& In = Inputs.GetInputs().AddDefaulted_GetRef();
				In.Texture         = FScreenPassTexture{ InputTexture, PixelRect };
				In.Metadata.Filter = SF_Bilinear;
			}
			Inputs.OverrideOutput = FScreenPassRenderTarget{
				FScreenPassTexture{ OutputTexture, PixelRect }, ERenderTargetLoadAction::ENoAction };

			FPassContext PassContext;
			PassContext.OutputViewRect = PixelRect;

			Proxy.Add(GraphBuilder, View, Inputs, PassContext);

			for (int32 Index = 0; Index < 4; ++Index)
			{
				FBlurTestDownloadParameters* Params = GraphBuilder.AllocParameters<FBlurTestDownloadParameters>();
				Params->OutputTexture = OutputTexture;

				FLinearColor* ResultPtr = &ResultRDG[Index];
				const int32 Col = ReadCols[Index];
				GraphBuilder.AddPass(
					RDG_EVENT_NAME("BlurStepTest.Download[%d]", Index), Params,
					ERDGPassFlags::Readback,
					[ResultPtr, Params, CenterRow, Col](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						const void* Data = RHICmdList.LockTexture2D(Params->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
						const FLinearColor* RowPtr = reinterpret_cast<const FLinearColor*>(
							static_cast<const uint8*>(Data) + CenterRow * Stride);
						FMemory::Memcpy(ResultPtr, &RowPtr[Col], sizeof(FLinearColor));
						RHICmdList.UnlockTexture2D(Params->OutputTexture->GetRHI(), 0, false);
					});
			}
		});

	// Tolerance accounts for FP16 intermediate and bilinear hardware precision.
	constexpr float Tol = 2e-3f;

	const FLinearColor& BlackFarField = ResultRDG[0]; // col  0 -- 31 pixels from boundary
	const FLinearColor& BlackBoundary = ResultRDG[1]; // col 31 -- first black pixel at edge
	const FLinearColor& WhiteBoundary = ResultRDG[2]; // col 32 -- first white pixel at edge
	const FLinearColor& WhiteFarField = ResultRDG[3]; // col 63 -- 31 pixels from boundary

	// Far-field pixels must be unaffected (blur radius 4 cannot reach 31 pixels away).
	UTEST_TRUE("BlackFarField is black", BlackFarField.R < Tol);
	UTEST_TRUE("WhiteFarField is white", WhiteFarField.R > 1.0f - Tol);

	// Boundary pixels must be blurred: strictly between 0 and 1.
	UTEST_TRUE("BlackBoundary is non-zero", BlackBoundary.R > Tol);
	UTEST_TRUE("BlackBoundary is non-one",  BlackBoundary.R < 1.0f - Tol);
	UTEST_TRUE("WhiteBoundary is non-zero", WhiteBoundary.R > Tol);
	UTEST_TRUE("WhiteBoundary is non-one",  WhiteBoundary.R < 1.0f - Tol);

	// Symmetry: col 31 and col 32 are mirror images of the step -> they sum to 1.
	UTEST_EQUAL_TOLERANCE("BoundarySum", BlackBoundary.R + WhiteBoundary.R, 1.0f, Tol);

	return true;
}

// Input: same step-function (left half = 0000, right half = 1111).
// With bAlphaOnly=true and radius 4, boundary pixels must have:
//   - RGB unchanged (step values -- pass-through, not blurred).
//   - Alpha blurred (strictly between 0 and 1).
// This distinguishes "alpha-only blur" from "full blur" at the shader level.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurAlphaOnlyPassTest, "Composite.UnitTests.BlurPassAlphaOnly",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurAlphaOnlyPassTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;

	static constexpr int32 ReadCols[4] = { 0, 31, 32, 63 };
	static constexpr int32 BlurRadius  = 4;

	TArray<FLinearColor> ResultRDG;
	ResultRDG.SetNumZeroed(4);

	FCompositePassBlurProxy BlurProxy(GetDefaultInputDeclArray());
	BlurProxy.Radius     = FIntPoint(BlurRadius, BlurRadius);
	BlurProxy.bAlphaOnly = true;

	FCompositeTestView TestView;
	DispatchAndWait(TestView.Get(),
		[&ResultRDG, Proxy = MoveTemp(BlurProxy)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
		{
			const FIntRect PixelRect(0, 0, GTestViewSize.X, GTestViewSize.Y);
			const int32 CenterRow = GTestViewSize.Y / 2;

			const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
				GTestViewSize, PF_A32B32G32R32F,
				FClearValueBinding::Black, ETextureCreateFlags::None);
			FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("BlurAlphaOnlyTest.Input"));

			const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
				GTestViewSize, PF_A32B32G32R32F,
				FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable);
			FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("BlurAlphaOnlyTest.Output"));

			// Upload: left half (cols 0-31) = black (0,0,0,0), right half (cols 32-63) = white (1,1,1,1).
			{
				FBlurTestUploadParameters* Params = GraphBuilder.AllocParameters<FBlurTestUploadParameters>();
				Params->InputTexture = InputTexture;

				GraphBuilder.AddPass(
					RDG_EVENT_NAME("BlurAlphaOnlyTest.Upload"), Params,
					ERDGPassFlags::Readback,
					[Params](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						void* Data = RHICmdList.LockTexture2D(Params->InputTexture->GetRHI(), 0, RLM_WriteOnly, Stride, false);
						for (int32 Row = 0; Row < GTestViewSize.Y; ++Row)
						{
							FLinearColor* RowPtr = reinterpret_cast<FLinearColor*>(static_cast<uint8*>(Data) + Row * Stride);
							for (int32 Col = 0; Col < GTestViewSize.X; ++Col)
							{
								RowPtr[Col] = (Col < GTestViewSize.X / 2)
									? FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)
									: FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
							}
						}
						RHICmdList.UnlockTexture2D(Params->InputTexture->GetRHI(), 0, false);
					});
			}

			FPassInputArray Inputs;
			{
				FPassInput& In = Inputs.GetInputs().AddDefaulted_GetRef();
				In.Texture         = FScreenPassTexture{ InputTexture, PixelRect };
				In.Metadata.Filter = SF_Bilinear;
			}
			Inputs.OverrideOutput = FScreenPassRenderTarget{
				FScreenPassTexture{ OutputTexture, PixelRect }, ERenderTargetLoadAction::ENoAction };

			FPassContext PassContext;
			PassContext.OutputViewRect = PixelRect;

			Proxy.Add(GraphBuilder, View, Inputs, PassContext);

			for (int32 Index = 0; Index < 4; ++Index)
			{
				FBlurTestDownloadParameters* Params = GraphBuilder.AllocParameters<FBlurTestDownloadParameters>();
				Params->OutputTexture = OutputTexture;

				FLinearColor* ResultPtr = &ResultRDG[Index];
				const int32 Col = ReadCols[Index];
				GraphBuilder.AddPass(
					RDG_EVENT_NAME("BlurAlphaOnlyTest.Download[%d]", Index), Params,
					ERDGPassFlags::Readback,
					[ResultPtr, Params, CenterRow, Col](FRHICommandListImmediate& RHICmdList)
					{
						uint32 Stride = 0;
						const void* Data = RHICmdList.LockTexture2D(Params->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
						const FLinearColor* RowPtr = reinterpret_cast<const FLinearColor*>(
							static_cast<const uint8*>(Data) + CenterRow * Stride);
						FMemory::Memcpy(ResultPtr, &RowPtr[Col], sizeof(FLinearColor));
						RHICmdList.UnlockTexture2D(Params->OutputTexture->GetRHI(), 0, false);
					});
			}
		});

	// Tolerance accounts for FP16 intermediate and bilinear hardware precision.
	constexpr float Tol = 2e-3f;

	const FLinearColor& BlackFarField = ResultRDG[0]; // col  0 -- 31 pixels from boundary
	const FLinearColor& BlackBoundary = ResultRDG[1]; // col 31 -- first black pixel at edge
	const FLinearColor& WhiteBoundary = ResultRDG[2]; // col 32 -- first white pixel at edge
	const FLinearColor& WhiteFarField = ResultRDG[3]; // col 63 -- 31 pixels from boundary

	// Far-field: neither RGB nor alpha is affected at radius 4 / 31-pixel distance.
	UTEST_TRUE("BlackFarField.R is black", BlackFarField.R < Tol);
	UTEST_TRUE("BlackFarField.A is zero",  BlackFarField.A < Tol);
	UTEST_TRUE("WhiteFarField.R is white", WhiteFarField.R > 1.0f - Tol);
	UTEST_TRUE("WhiteFarField.A is one",   WhiteFarField.A > 1.0f - Tol);

	// Boundary RGB: pass-through -- must NOT be blurred.
	UTEST_TRUE("BlackBoundary.R is not blurred", BlackBoundary.R < Tol);
	UTEST_TRUE("WhiteBoundary.R is not blurred", WhiteBoundary.R > 1.0f - Tol);

	// Boundary alpha: must BE blurred (strictly between 0 and 1).
	UTEST_TRUE("BlackBoundary.A is non-zero",  BlackBoundary.A > Tol);
	UTEST_TRUE("BlackBoundary.A is non-one",   BlackBoundary.A < 1.0f - Tol);
	UTEST_TRUE("WhiteBoundary.A is non-zero",  WhiteBoundary.A > Tol);
	UTEST_TRUE("WhiteBoundary.A is non-one",   WhiteBoundary.A < 1.0f - Tol);

	return true;
}

// The claim under test is that blurring encoded data is wrong and that the option fixes it, so the
// test has to distinguish "averaged the numbers" from "averaged the light the numbers stand for".
// All three runs use the same input; only the option and the declared encoding move.
//
// Input alternates columns between two levels, and both radii are 2. Every row is identical, so the
// vertical pass is the identity whatever it does -- which is what isolates the horizontal pass, the one
// carrying the re-encode. Additional row-pattern runs below exercise decoding. At radius 2 the Gaussian reaches +/-2, so a centre texel on an even column
// sees A at 0 and +/-2 and B at +/-1, and the weighted mean is a fixed function of A and B alone.
//
// Decoded taps must be weighted individually: hardware pairing would blend encoded texels before decoding.
//
// sRGB encoding is concave, so blurring encoded values comes back dark: 0.4188 against the 0.5283 that
// the same kernel produces in linear light. Dropping the decode lands on Encode(0.4188) = 0.679; dropping the encode
// lands on 0.2413, so no single half of the bracket passes on its own.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurLinearSpacePassTest, "Composite.UnitTests.BlurPassLinearSpace",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurLinearSpacePassTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;

	const auto RunBlur = [](
		bool bFilterInLinearSpace,
		EEncoding Encoding,
		bool bRows = false,
		bool bPadded = false,
		FIntPoint Radius = FIntPoint(2, 2),
		bool bAlphaOnly = false,
		FIntPoint Read = FIntPoint(32, 16),
		float InputScale = 1.0f,
		FLinearColor RGBOffset = FLinearColor::Black,
		bool bOverrideOutput = true,
		EPixelFormat InputFormat = PF_A32B32G32R32F,
		FIntPoint OutputSize = GTestViewSize,
		EPixelFormat* OutOutputFormat = nullptr) -> FLinearColor
	{
		FLinearColor Result = FLinearColor::Black;

		FCompositePassBlurProxy BlurProxy(GetDefaultInputDeclArray());
		BlurProxy.Radius               = Radius;
		BlurProxy.bAlphaOnly           = bAlphaOnly;
		BlurProxy.bFilterInLinearSpace = bFilterInLinearSpace;

		FCompositeTestView TestView;
		DispatchAndWait(TestView.Get(),
			[&Result, Encoding, bRows, bPadded, Read, InputScale, RGBOffset, bOverrideOutput,
				InputFormat, OutputSize, OutOutputFormat, Proxy = MoveTemp(BlurProxy)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
			{
				const FIntRect PixelRect(FIntPoint::ZeroValue, OutputSize);
				const FIntPoint Offset = bPadded ? FIntPoint(7, 3) : FIntPoint::ZeroValue;
				const FIntPoint Extent = bPadded ? GTestViewSize + FIntPoint(16, 8) : GTestViewSize;
				const FIntRect InputRect(Offset, Offset + GTestViewSize);

				const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
					Extent, InputFormat,
					FClearValueBinding::Black, ETextureCreateFlags::None);
				FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("BlurLinearSpaceTest.Input"));

				const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
					OutputSize, PF_A32B32G32R32F,
					FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable);
				FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("BlurLinearSpaceTest.Output"));

				// Alternating columns. Alpha alternates on a different pair: it carries no encoding, so
				// it must land on the same weighted mean in every run -- a bracket applied to the whole
				// float4 rather than to .rgb would move it.
				{
					FBlurTestUploadParameters* Params = GraphBuilder.AllocParameters<FBlurTestUploadParameters>();
					Params->InputTexture = InputTexture;

					GraphBuilder.AddPass(
						RDG_EVENT_NAME("BlurLinearSpaceTest.Upload"), Params,
						ERDGPassFlags::Readback,
						[Params, bRows, Offset, Extent, InputScale, RGBOffset, InputFormat](FRHICommandListImmediate& RHICmdList)
						{
							uint32 Stride = 0;
							void* Data = RHICmdList.LockTexture2D(Params->InputTexture->GetRHI(), 0, RLM_WriteOnly, Stride, false);
							for (int32 Row = 0; Row < Extent.Y; ++Row)
							{
								uint8* RowPtr = static_cast<uint8*>(Data) + Row * Stride;
								for (int32 Col = 0; Col < Extent.X; ++Col)
								{
									const int32 X = Col - Offset.X;
									const int32 Y = Row - Offset.Y;
									const bool bInside = X >= 0 && X < GTestViewSize.X && Y >= 0 && Y < GTestViewSize.Y;
									FLinearColor Color = !bInside ? FLinearColor(8, 16, 32, 0.95f)
										: ((bRows ? Y : X) % 2 == 0 ? FLinearColor(0.2f, 0.2f, 0.2f, 0.2f) : FLinearColor(0.8f, 0.8f, 0.8f, 0.6f));
									Color.R = Color.R * InputScale + RGBOffset.R;
									Color.G = Color.G * InputScale + RGBOffset.G;
									Color.B = Color.B * InputScale + RGBOffset.B;

									if (InputFormat == PF_FloatRGBA)
									{
										reinterpret_cast<FFloat16Color*>(RowPtr)[Col] = FFloat16Color(Color);
									}
									else
									{
										reinterpret_cast<FLinearColor*>(RowPtr)[Col] = Color;
									}
								}
							}
							RHICmdList.UnlockTexture2D(Params->InputTexture->GetRHI(), 0, false);
						});
				}

				FPassInputArray Inputs;
				{
					FPassInput& In = Inputs.GetInputs().AddDefaulted_GetRef();
					In.Texture           = FScreenPassTexture{ InputTexture, InputRect };
					In.Metadata.Filter   = SF_Bilinear;

					// The generator's numbers go into the texture verbatim; this only declares what space
					// they are to be read as, which is the production case of an sRGB plate in a float buffer.
					In.Metadata.Encoding = Encoding;
				}
				if (bOverrideOutput)
				{
					Inputs.OverrideOutput = FScreenPassRenderTarget{
						FScreenPassTexture{ OutputTexture, PixelRect }, ERenderTargetLoadAction::ENoAction };
				}

				FPassContext PassContext;
				PassContext.OutputViewRect = PixelRect;

				const FPassTexture Output = Proxy.Add(GraphBuilder, View, Inputs, PassContext);
				if (OutOutputFormat)
				{
					*OutOutputFormat = Output.Texture.Texture->Desc.Format;
				}

				if (!bOverrideOutput)
				{
					// Convert to FP32 for readback even when the pass returns a narrower format.
					AddDrawTexturePass(GraphBuilder, View, Output.Texture, FScreenPassTexture{ OutputTexture, PixelRect });
				}

				{
					FBlurTestDownloadParameters* Params = GraphBuilder.AllocParameters<FBlurTestDownloadParameters>();
					Params->OutputTexture = OutputTexture;

					FLinearColor* ResultPtr = &Result;
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("BlurLinearSpaceTest.Download"), Params,
						ERDGPassFlags::Readback,
						[ResultPtr, Params, Read](FRHICommandListImmediate& RHICmdList)
						{
							uint32 Stride = 0;
							const void* Data = RHICmdList.LockTexture2D(Params->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
							const FLinearColor* RowPtr = reinterpret_cast<const FLinearColor*>(
								static_cast<const uint8*>(Data) + Read.Y * Stride);
							FMemory::Memcpy(ResultPtr, &RowPtr[Read.X], sizeof(FLinearColor));
							RHICmdList.UnlockTexture2D(Params->OutputTexture->GetRHI(), 0, false);
						});
				}
			});

		return Result;
	};

	// Gaussian weights at radius 2: centre 1, +/-1 0.2911934, +/-2 0.0071919, normalized by 1.5967705.
	constexpr float EncodedBlur = 0.4188f;   // the same kernel over the encoded numbers
	constexpr float LinearBlur  = 0.5283f;   // Encode(kernel over decoded numbers)
	constexpr float AlphaBlur   = 0.3459f;   // alpha, which no run transforms

	// The input and output are FP32 and the intermediate is never narrowed, so this is generous.
	constexpr float Tol = 2e-3f;

	const FLinearColor Encoded = RunBlur(/*bFilterInLinearSpace =*/ false, EEncoding::sRGB);
	const FLinearColor Linear  = RunBlur(/*bFilterInLinearSpace =*/ true,  EEncoding::sRGB);

	// Off: the encoded numbers are blurred directly, which is the current shipping behaviour.
	UTEST_EQUAL_TOLERANCE("Off blurs the encoded values", Encoded.R, EncodedBlur, Tol);
	UTEST_EQUAL_TOLERANCE("Off leaves green with the same encoded blur", Encoded.G, EncodedBlur, Tol);
	UTEST_EQUAL_TOLERANCE("Off leaves blue with the same encoded blur", Encoded.B, EncodedBlur, Tol);

	// On: decoded, blurred, re-encoded. Every channel, so a decode wired to .r alone would fail here.
	UTEST_EQUAL_TOLERANCE("On blurs in linear and re-encodes", Linear.R, LinearBlur, Tol);
	UTEST_EQUAL_TOLERANCE("On applies the bracket to green", Linear.G, LinearBlur, Tol);
	UTEST_EQUAL_TOLERANCE("On applies the bracket to blue", Linear.B, LinearBlur, Tol);

	// The direction is the whole point: blurring encoded data is what darkens the result.
	UTEST_TRUE("Linear-space blurring is the brighter of the two", Linear.R > Encoded.R + 0.05f);

	UTEST_EQUAL_TOLERANCE("Off leaves alpha at the untransformed blur", Encoded.A, AlphaBlur, Tol);
	UTEST_EQUAL_TOLERANCE("On leaves alpha at the untransformed blur", Linear.A, AlphaBlur, Tol);

	// Encoding is metadata, not a setting the pass gets to assume: on a linear input there is no
	// transfer function to undo, so the option must be inert. This is what makes it safe to leave
	// enabled on a chain whose inputs vary, and it pins the sign convention -- a bracket that decoded
	// where it meant to encode would show up here as an unprompted shift.
	const FLinearColor Inert = RunBlur(/*bFilterInLinearSpace =*/ true, EEncoding::Linear);

	UTEST_EQUAL_TOLERANCE("On is inert for a linear input", Inert.R, EncodedBlur, Tol);
	UTEST_EQUAL_TOLERANCE("On is inert for a linear input's alpha", Inert.A, AlphaBlur, Tol);

	// Rows expose blending before decode in the vertical pass; column-only patterns are constant along that axis.
	for (const bool bRows : { false, true })
	{
		for (const bool bPadded : { false, true })
		{
			const FLinearColor Off = RunBlur(false, EEncoding::sRGB, bRows, bPadded);
			const FLinearColor On = RunBlur(true, EEncoding::sRGB, bRows, bPadded);
			UTEST_EQUAL_TOLERANCE("Both axes: encoded kernel", Off.R, EncodedBlur, Tol);
			UTEST_EQUAL_TOLERANCE("Both axes: decoded kernel", On.R, LinearBlur, Tol);
			UTEST_EQUAL_TOLERANCE("Both axes: alpha kernel", On.A, AlphaBlur, Tol);

			const FIntPoint OneAxis = bRows ? FIntPoint(0, 2) : FIntPoint(2, 0);
			const FLinearColor Single = RunBlur(true, EEncoding::sRGB, bRows, bPadded, OneAxis);
			UTEST_EQUAL_TOLERANCE("One draw still brackets", Single.R, LinearBlur, Tol);
			const FLinearColor AlphaOnly = RunBlur(true, EEncoding::sRGB, bRows, bPadded, OneAxis, true);
			UTEST_EQUAL_TOLERANCE("Alpha Only preserves encoded RGB", AlphaOnly.R, 0.2f, Tol);
			UTEST_EQUAL_TOLERANCE("Alpha Only filters alpha", AlphaOnly.A, AlphaBlur, Tol);
		}
	}
	for (const bool bLinear : { false, true })
	{
		// At the first row a clamped negative tap repeats row zero. Compare padded and tight
		// inputs to expose poison at the view edge, in addition to the exact kernel above.
		const FLinearColor TightEdge = RunBlur(bLinear, EEncoding::sRGB, true, false, FIntPoint(2, 2), false, FIntPoint(0, 0));
		const FLinearColor PaddedEdge = RunBlur(bLinear, EEncoding::sRGB, true, true, FIntPoint(2, 2), false, FIntPoint(0, 0));
		UTEST_EQUAL_TOLERANCE("View-edge RGB clamp", PaddedEdge.R, TightEdge.R, Tol);
		UTEST_EQUAL_TOLERANCE("View-edge alpha clamp", PaddedEdge.A, TightEdge.A, Tol);
	}
	const FLinearColor Huge = RunBlur(true, EEncoding::sRGB, true, true, FIntPoint(MAX_int32, MAX_int32));
	const FLinearColor Max = RunBlur(true, EEncoding::sRGB, true, true, FIntPoint(64, 64));
	UTEST_EQUAL_TOLERANCE("Runtime radius bound", Huge.R, Max.R, Tol);
	const FLinearColor Zero = RunBlur(true, EEncoding::sRGB, true, true, FIntPoint(-10, 0));
	UTEST_EQUAL_TOLERANCE("Nonpositive radii pass through", Zero.R, 0.2f, Tol);
	const FLinearColor HDR = RunBlur(true, EEncoding::Linear, false, false, FIntPoint(2, 2), false, FIntPoint(32, 16), 100000.0f);
	UTEST_EQUAL_TOLERANCE("FP32 intermediate preserves HDR", HDR.R, Inert.R * 100000.0f, 1.0f);

	// Values above half-float range must survive the pass-owned output as well as an FP32 override.
	for (const FIntPoint Radius : { FIntPoint(2, 0), FIntPoint(0, 2), FIntPoint(2, 2), FIntPoint(0, 0) })
	{
		const bool bRows = Radius.X == 0;
		const FLinearColor Overridden = RunBlur(true, EEncoding::Linear, bRows, true, Radius, false,
			FIntPoint(32, 16), 1000000.0f);
		const FLinearColor Allocated = RunBlur(true, EEncoding::Linear, bRows, true, Radius, false,
			FIntPoint(32, 16), 1000000.0f, FLinearColor::Black, false);
		const FString Label = FString::Printf(TEXT("FP32 output radius=(%d,%d)"), Radius.X, Radius.Y);
		TestTrue(Label + TEXT(" finite RGB"), FMath::IsFinite(Allocated.R) && FMath::IsFinite(Allocated.G) && FMath::IsFinite(Allocated.B));
		TestEqual(Label + TEXT(" red matches override"), Allocated.R, Overridden.R, 4.0f);
		TestEqual(Label + TEXT(" green matches override"), Allocated.G, Overridden.G, 4.0f);
		TestEqual(Label + TEXT(" blue matches override"), Allocated.B, Overridden.B, 4.0f);
		TestEqual(Label + TEXT(" alpha matches override"), Allocated.A, Overridden.A, Tol);
	}

	// Red mixes negative and HDR taps, green is entirely negative, and blue is positive HDR.
	const FLinearColor RGBOffset(-1.0f, -4.0f, 0.0f, 0.0f);
	constexpr float BrightWeight = 0.364732359f;
	const float ExpectedRed = FMath::Pow(BrightWeight * FMath::Pow(2.2f, 2.2f)
		- (1.0f - BrightWeight) * FMath::Pow(0.2f, 2.2f), 1.0f / 2.2f);
	const float ExpectedGreen = -FMath::Pow((1.0f - BrightWeight) * FMath::Pow(3.2f, 2.2f)
		+ BrightWeight * FMath::Pow(0.8f, 2.2f), 1.0f / 2.2f);
	const float ExpectedBlue = FMath::Pow((1.0f - BrightWeight) * FMath::Pow(0.8f, 2.2f)
		+ BrightWeight * FMath::Pow(3.2f, 2.2f), 1.0f / 2.2f);
	for (const bool bRows : { false, true })
	{
		const FIntPoint OneAxis = bRows ? FIntPoint(0, 2) : FIntPoint(2, 0);
		for (const FIntPoint Radius : { OneAxis, FIntPoint(2, 2) })
		{
			const FString Label = FString::Printf(TEXT("Signed gamma rows=%d radius=(%d,%d)"), bRows, Radius.X, Radius.Y);
			const FLinearColor Gamma = RunBlur(true, EEncoding::Gamma, bRows, true, Radius, false, FIntPoint(32, 16), 4.0f, RGBOffset);
			TestTrue(Label + TEXT(" finite RGB"), FMath::IsFinite(Gamma.R) && FMath::IsFinite(Gamma.G) && FMath::IsFinite(Gamma.B));
			TestEqual(Label + TEXT(" preserves negative taps before weighting"), Gamma.R, ExpectedRed, Tol);
			TestEqual(Label + TEXT(" preserves negative gamma"), Gamma.G, ExpectedGreen, Tol);
			TestEqual(Label + TEXT(" preserves HDR"), Gamma.B, ExpectedBlue, Tol);
			TestEqual(Label + TEXT(" preserves alpha"), Gamma.A, AlphaBlur, Tol);

			const FLinearColor SignedLinear = RunBlur(true, EEncoding::Linear, bRows, true, Radius, false, FIntPoint(32, 16), 4.0f, RGBOffset);
			const FLinearColor Disabled = RunBlur(false, EEncoding::Gamma, bRows, true, Radius, false, FIntPoint(32, 16), 4.0f, RGBOffset);
			const FLinearColor AlphaOnly = RunBlur(true, EEncoding::Gamma, bRows, true, Radius, true, FIntPoint(32, 16), 4.0f, RGBOffset);
			TestEqual(Label + TEXT(" linear retains signed RGB"), SignedLinear.G, 4.0f * EncodedBlur - 4.0f, Tol);
			TestEqual(Label + TEXT(" disabled retains signed RGB"), Disabled.G, SignedLinear.G, Tol);
			TestEqual(Label + TEXT(" Alpha Only retains signed RGB"), AlphaOnly.G, -3.2f, Tol);
			TestEqual(Label + TEXT(" Alpha Only preserves positive RGB"), AlphaOnly.B, 0.8f, Tol);
			TestEqual(Label + TEXT(" Alpha Only filters alpha"), AlphaOnly.A, AlphaBlur, Tol);
		}
	}

	struct FPrecisionScenario
	{
		const TCHAR* Name;
		FIntPoint Radius;
		FIntPoint OutputSize;
	};
	const FPrecisionScenario PrecisionScenarios[] =
	{
		{ TEXT("PassThrough"), FIntPoint(0, 0), GTestViewSize },
		{ TEXT("Horizontal7"), FIntPoint(7, 0), GTestViewSize },
		{ TEXT("Horizontal8"), FIntPoint(8, 0), GTestViewSize },
		{ TEXT("Vertical7"), FIntPoint(0, 7), GTestViewSize },
		{ TEXT("Vertical8"), FIntPoint(0, 8), GTestViewSize },
		{ TEXT("TwoAxes8"), FIntPoint(8, 8), GTestViewSize },
		{ TEXT("HalfSize15"), FIntPoint(15, 15), GTestViewSize / 2 },
		{ TEXT("HalfSize16"), FIntPoint(16, 16), GTestViewSize / 2 },
		{ TEXT("NonIntegerResize"), FIntPoint(32, 32), GTestViewSize * 3 / 4 },
		{ TEXT("Upscale"), FIntPoint(8, 8), GTestViewSize * 2 },
	};

	// Encoded 100 fits decoded FP16 range for both encodings; 200 requires FP32 storage.
	for (const EPixelFormat InputFormat : { PF_FloatRGBA, PF_A32B32G32R32F })
	{
		const float Value = InputFormat == PF_FloatRGBA ? 100.0f : 200.0f;

		for (const EEncoding Encoding : { EEncoding::Gamma, EEncoding::sRGB })
		{
			for (const FPrecisionScenario& Scenario : PrecisionScenarios)
			{
				for (const bool bOverrideOutput : { false, true })
				{
					EPixelFormat OutputFormat = PF_Unknown;
					const FLinearColor Actual = RunBlur(
						true, Encoding, false, false, Scenario.Radius, false, FIntPoint(8, 8),
						0.0f, FLinearColor(Value, -Value, 0.0f, 0.0f),
						bOverrideOutput, InputFormat, Scenario.OutputSize, &OutputFormat);

					const FString Label = FString::Printf(
						TEXT("Decoded range %s format=%d encoding=%d override=%d"),
						Scenario.Name, static_cast<int32>(InputFormat), static_cast<int32>(Encoding), bOverrideOutput);

					// Without an override, a non-FP32 input is written in the configured scene-color format,
					// which need not hold this range.
					if (!bOverrideOutput && InputFormat != PF_A32B32G32R32F && OutputFormat != InputFormat)
					{
						AddInfo(Label + TEXT(" skipped: the scene-color format differs from the input format"));
						continue;
					}

					TestEqual(Label + TEXT(" preserves positive HDR"), Actual.R, Value, 0.25f);
					TestEqual(Label + TEXT(" preserves negative HDR"), Actual.G, -Value, 0.25f);
					TestEqual(Label + TEXT(" preserves zero"), Actual.B, 0.0f, Tol);
					TestEqual(Label + TEXT(" preserves output format"), OutputFormat,
						bOverrideOutput ? PF_A32B32G32R32F : InputFormat);
				}
			}
		}
	}

	for (const FIntPoint Radius : {
		FIntPoint(1, 0), FIntPoint(0, 1), FIntPoint(3, 0), FIntPoint(0, 3), FIntPoint(8, 0), FIntPoint(0, 8) })
	{
		const bool bRows = Radius.X == 0;
		const FLinearColor LinearTaps = RunBlur(true, EEncoding::Linear, bRows, true, Radius);

		// Symmetric negative inputs must be the odd extension of the positive result.
		const FLinearColor Positive = RunBlur(true, EEncoding::Gamma, bRows, true, Radius);
		const FLinearColor Negative = RunBlur(true, EEncoding::Gamma, bRows, true, Radius, false,
			FIntPoint(32, 16), -1.0f);

		UTEST_TRUE("Odd-radius kernel reaches neighboring texels", LinearTaps.R > 0.2f && LinearTaps.R < 0.8f);
		UTEST_EQUAL_TOLERANCE("Signed gamma is symmetric", Negative.R, -Positive.R, Tol);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurKernelReferenceTest, "Composite.UnitTests.BlurPassKernelReference",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurKernelReferenceTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;

	struct FEncodingScenario
	{
		EEncoding Encoding;
		float Gamma;
	};
	const FEncodingScenario Encodings[] =
	{
		{ EEncoding::Linear, 2.2f },
		{ EEncoding::sRGB, 2.2f },
		{ EEncoding::Gamma, 2.2f },
		{ EEncoding::Gamma, 1.8f },
	};

	for (const FEncodingScenario& Scenario : Encodings)
	{
		const EEncoding Encoding = Scenario.Encoding;
		const double Gamma = Scenario.Gamma;
		const auto Decode = [Encoding, Gamma](double Value)
		{
			if (Encoding == EEncoding::Gamma)
			{
				return FMath::Pow(Value, Gamma);
			}

			if (Encoding == EEncoding::sRGB)
			{
				return FMath::Pow((Value + 0.055) / 1.055, 2.4);
			}

			return Value;
		};

		for (const EPixelFormat InputFormat : { PF_FloatRGBA, PF_A32B32G32R32F })
		{
			for (const int32 Radius : { 1, 3, 4, 8, 31, 64 })
			{
				for (const FIntPoint OutputSize : {
					GTestViewSize, GTestViewSize / 2, GTestViewSize / 4, GTestViewSize * 3 / 4, GTestViewSize * 2 })
				{
					for (const bool bRows : { false, true })
					{
						const int32 InputLength = bRows ? GTestViewSize.Y : GTestViewSize.X;
						const int32 OutputLength = bRows ? OutputSize.Y : OutputSize.X;

						for (const int32 ReadAxis : { 0, OutputLength / 2, OutputLength - 1 })
						{
							const double Position = (ReadAxis + 0.5) * InputLength / OutputLength - 0.5;
							double ColorSum = 0.0;
							double AlphaSum = 0.0;
							double WeightSum = 0.0;

							// Independent reference: the full discrete convolution with decoded bilinear taps.
							for (int32 Offset = -Radius; Offset <= Radius; ++Offset)
							{
								const double Distance = UE_DOUBLE_PI * Offset / Radius;
								const double Weight = FMath::Exp(-0.5 * Distance * Distance);

								const int32 Low = FMath::FloorToInt(Position + Offset);
								const double Fraction = Position + Offset - Low;
								const double LowValue = FMath::Clamp(Low, 0, InputLength - 1) % 2 == 0 ? 0.2 : 0.8;
								const double HighValue = FMath::Clamp(Low + 1, 0, InputLength - 1) % 2 == 0 ? 0.2 : 0.8;

								ColorSum += Weight * FMath::Lerp(Decode(LowValue), Decode(HighValue), Fraction);
								AlphaSum += Weight * FMath::Lerp(LowValue, HighValue, Fraction);
								WeightSum += Weight;
							}

							double ExpectedColor = ColorSum / WeightSum;
							if (Encoding == EEncoding::Gamma)
							{
								ExpectedColor = FMath::Pow(ExpectedColor, 1.0 / Gamma);
							}
							else if (Encoding == EEncoding::sRGB)
							{
								ExpectedColor = 1.055 * FMath::Pow(ExpectedColor, 1.0 / 2.4) - 0.055;
							}

							const FIntPoint ReadTexel = bRows ? FIntPoint(0, ReadAxis) : FIntPoint(ReadAxis, 0);
							const FLinearColor Actual = Blur::RunResizeScenario(OutputSize, FIntPoint(Radius, Radius), bRows,
								true, true, true, false, Encoding, ReadTexel, InputFormat, Scenario.Gamma);

							const FString Label = FString::Printf(
								TEXT("Kernel reference format=%d encoding=%d gamma=%.1f radius=%d output=%dx%d rows=%d texel=%d"),
								static_cast<int32>(InputFormat), static_cast<int32>(Encoding), Gamma, Radius, OutputSize.X, OutputSize.Y, bRows, ReadAxis);
							TestEqual(Label + TEXT(" RGB"), Actual.R, static_cast<float>(ExpectedColor), 2e-3f);
							TestEqual(Label + TEXT(" alpha"), Actual.A, static_cast<float>(AlphaSum / WeightSum), 2e-3f);
						}
					}
				}
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeBlurResizeRadiusTest, "Composite.UnitTests.BlurPassResizeRadius",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeBlurResizeRadiusTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;

	for (const EEncoding Encoding : { EEncoding::Linear, EEncoding::sRGB, EEncoding::Gamma })
	{
		for (const bool bInverted : { false, true })
		{
			for (const FIntPoint OutputSize : { GTestViewSize * 2, GTestViewSize * 3 / 4 })
			{
				// Transposing an isotropic blur and scale must preserve the response to the same stripes.
				const FIntPoint ReadTexel(7, 7);
				const FLinearColor Columns = Blur::RunResizeScenario(OutputSize, FIntPoint(2, 2), false,
					true, true, bInverted, false, Encoding, ReadTexel);
				const FLinearColor Rows = Blur::RunResizeScenario(OutputSize, FIntPoint(2, 2), true,
					true, true, bInverted, false, Encoding, ReadTexel);
				UTEST_EQUAL_TOLERANCE("Resize keeps both radii in source pixels", Columns.A, Rows.A, 2e-3f);
				UTEST_EQUAL_TOLERANCE("Transpose preserves filtered color", Columns.R, Rows.R, 2e-3f);
				// A radius-two discrete Gaussian on 0.2/0.8 stripes, followed by linear interpolation.
				// At 2x the source coordinate is 3.25; at 3/4x it is 9.5.
				const float ExpectedAlpha = OutputSize.X == GTestViewSize.X * 2 ? 0.5405769f : 0.5f;
				UTEST_EQUAL_TOLERANCE("Resize preserves the source Gaussian response", Columns.A, ExpectedAlpha, 5e-4f);
			}
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

} // namespace UE::Composite::Tests

