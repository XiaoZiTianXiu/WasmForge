// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "RenderGraphBuilder.h"
#include "RHI.h"
#include "ScreenPass.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "UObject/StrongObjectPtr.h"

#include "Passes/CompositePassColorKeyer.h"
#include "Tests/CompositeTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace UE::Composite::Tests
{

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeColorKeyerScreenTypeTest,
	"Composite.UnitTests.ColorKeyer.ScreenTypeSetter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeColorKeyerScreenTypeTest::RunTest(const FString& Parameter)
{
	UCompositePassColorKeyer* Keyer = NewObject<UCompositePassColorKeyer>();
	const ECompositeColorKeyerScreenType ScreenTypes[] = {
		ECompositeColorKeyerScreenType::Red, ECompositeColorKeyerScreenType::Green, ECompositeColorKeyerScreenType::Blue
	};
	const FLinearColor Colors[] = { FLinearColor::Red, FLinearColor::Green, FLinearColor::Blue };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(ScreenTypes); ++Index)
	{
		Keyer->SetScreenType(ScreenTypes[Index]);
		TestEqual(TEXT("Changing screen type also resets the key color"), Keyer->KeyColor, Colors[Index]);
	}
	return true;
}

// -- Upload/download parameter structs --

BEGIN_SHADER_PARAMETER_STRUCT(FColorKeyerTestUploadParameters, )
	RDG_TEXTURE_ACCESS(InputTexture, ERHIAccess::CopyDest)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FColorKeyerTestDownloadParameters, )
	RDG_TEXTURE_ACCESS(OutputTexture, ERHIAccess::CopySrc)
END_SHADER_PARAMETER_STRUCT()

namespace ColorKeyer  // unique name prevents symbol collision in unity builds
{

struct FColorKeyerScenario
{
	const TCHAR* Label;
	FLinearColor  Input;
	FLinearColor  KeyColor;
	float         RedWeight;
	float         BlueWeight;
	float         AlphaMin;
	float         AlphaMax;
	bool          bInvertAlpha;
	FLinearColor  Expected;  // premultiplied output
	float         GreenWeight = 0.5f;
	bool          bUseCleanPlate = false;
	bool          bInputIsPremultiplied = true;
	bool          bInputInvertedAlpha = false;
	bool          bChainKeyer = false;
	TOptional<FLinearColor> LegacyExpected;
	ECompositeColorKeyerScreenType ScreenType = ECompositeColorKeyerScreenType::Green;
	bool          bDespillOnly = false;
};

static const TArray<FColorKeyerScenario> GScenarios = []
{
	TArray<FColorKeyerScenario> Scenarios =
	{
		// Pixel identical to the key color → fully keyed out. Alpha=0, RGB premultiplied to zero.
		{ TEXT("GreenOnGreen"),   { 0.0f, 1.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f, 1.0f }, 0.5f, 0.5f, 0.0f, 1.0f, false, { 0.0f, 0.0f, 0.0f, 0.0f } },
		// Pixel has no key-channel content → fully preserved. Alpha=1, RGB premultiplied unchanged.
		{ TEXT("RedOnGreen"),     { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f, 1.0f }, 0.5f, 0.5f, 0.0f, 1.0f, false, { 1.0f, 0.0f, 0.0f, 1.0f } },
		// Inverted alpha: fully-keyed pixel gets alpha=1. Fill is zero, so premultiplied RGB stays zero.
		{ TEXT("GreenInverted"),  { 0.0f, 1.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f, 1.0f }, 0.5f, 0.5f, 0.0f, 1.0f, true,  { 0.0f, 0.0f, 0.0f, 1.0f } },
	};

	const auto Add = [&Scenarios](const TCHAR* Label, FLinearColor Input, FLinearColor KeyColor, FLinearColor Expected) -> FColorKeyerScenario&
	{
		return Scenarios.Add_GetRef({ Label, Input, KeyColor, 0.5f, 0.5f, 0.0f, 1.0f, false, Expected });
	};
	// Neutral foreground mixed over primary, secondary and non-primary screen colors.
	Add(TEXT("RedEdge"), { 0.7f, 0.2f, 0.2f, 1.0f }, FLinearColor::Red, { 0.2f, 0.2f, 0.2f, 0.5f }).ScreenType = ECompositeColorKeyerScreenType::Red;
	Add(TEXT("BlueEdge"), { 0.2f, 0.2f, 0.7f, 1.0f }, FLinearColor::Blue, { 0.2f, 0.2f, 0.2f, 0.5f }).ScreenType = ECompositeColorKeyerScreenType::Blue;
	Add(TEXT("CyanEdge"), { 0.2f, 0.7f, 0.7f, 1.0f }, { 0.0f, 1.0f, 1.0f }, { 0.2f, 0.2f, 0.2f, 0.5f });
	Add(TEXT("YellowEdge"), { 0.7f, 0.7f, 0.2f, 1.0f }, { 1.0f, 1.0f, 0.0f }, { 0.2f, 0.2f, 0.2f, 0.5f });
	Add(TEXT("MagentaEdge"), { 0.7f, 0.2f, 0.7f, 1.0f }, { 1.0f, 0.0f, 1.0f }, { 0.2f, 0.2f, 0.2f, 0.5f }).ScreenType = ECompositeColorKeyerScreenType::Red;
	Add(TEXT("TintedCleanPlate"), { 0.25f, 0.6f, 0.5f, 1.0f }, { 0.1f, 0.8f, 0.6f }, { 0.2f, 0.2f, 0.2f, 0.5f }).bUseCleanPlate = true;
	Add(TEXT("NeutralScreen"), FLinearColor::Red, { 0.5f, 0.5f, 0.5f }, FLinearColor::Red);
	// Tuned weights must still remove spill; the projection opacity floor protects all channels.
	FColorKeyerScenario& Weighted = Add(TEXT("WeightedBlueEdge"), { 0.3f, 0.1f, 0.25f, 1.0f }, FLinearColor::Blue, { 0.3f, 0.1f, 0.08f, 0.83f });
	Weighted.RedWeight = Weighted.GreenWeight = 0.2f;
	Weighted.ScreenType = ECompositeColorKeyerScreenType::Blue;
	Add(TEXT("BrightBlueFill"), { 0.1f, 0.9f, 0.8f, 1.0f }, FLinearColor::Green, { 0.1f, 0.45f, 0.8f, 0.8f }).LegacyExpected = FLinearColor(0.1f, 0.45f, 0.8f, 0.55f);
	// Deliberately select green against a blue reference: only legacy must honor ScreenType.
	Add(TEXT("ExplicitBacking"), { 0.2f, 0.2f, 0.7f, 1.0f }, FLinearColor::Blue, { 0.2f, 0.2f, 0.2f, 0.5f }).LegacyExpected = FLinearColor(0.2f, 0.2f, 0.7f, 1.0f);
	// Explicit input encodings and one real two-pass chain cover the shared alpha contract.
	Add(TEXT("PremultipliedInput"), { 0.1f, 0.35f, 0.1f, 0.5f }, FLinearColor::Green, { 0.1f, 0.1f, 0.1f, 0.25f });
	Add(TEXT("StraightInput"), { 0.2f, 0.7f, 0.2f, 0.5f }, FLinearColor::Green, { 0.1f, 0.1f, 0.1f, 0.25f }).bInputIsPremultiplied = false;
	Add(TEXT("InvertedResourceAlpha"), { 0.1f, 0.35f, 0.1f, 0.5f }, FLinearColor::Green, { 0.1f, 0.1f, 0.1f, 0.75f }).bInputInvertedAlpha = true;
	Add(TEXT("TransparentInvertedKey"), FLinearColor::Transparent, FLinearColor::Green, FLinearColor::Transparent).bInvertAlpha = true;
	Add(TEXT("ChainedKeys"), { 0.25f, 0.75f, 0.25f, 1.0f }, FLinearColor::Green, { 0.25f, 0.25f, 0.25f, 0.5f }).bChainKeyer = true;
	// Both CVar values must route despill-only through a compiled variant, leaving coverage intact.
	Add(TEXT("DespillOnly"), { 0.1f, 0.35f, 0.1f, 0.5f }, FLinearColor::Green, { 0.1f, 0.35f, 0.1f, 0.5f }).bDespillOnly = true;
	return Scenarios;
}();

}  // namespace ColorKeyer

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FCompositeColorKeyerPassTest, "Composite.UnitTests.ColorKeyerPass",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FCompositeColorKeyerPassTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Add(TEXT("Legacy"));
	OutTestCommands.Add(TEXT("Legacy"));
	OutBeautifiedNames.Add(TEXT("ChromaProjection"));
	OutTestCommands.Add(TEXT("ChromaProjection"));
}

bool FCompositeColorKeyerPassTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace ColorKeyer;

	const bool bUseChromaProjection = Parameter == TEXT("ChromaProjection");
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Composite.ColorKeyer.UseChromaProjection"));
	UTEST_NOT_NULL(TEXT("Chroma Projection CVar"), CVar);
	TGuardConsoleVariable<int32> CVarGuard(CVar, bUseChromaProjection ? 1 : 0, static_cast<EConsoleVariableFlags>(CVar->GetFlags() & ECVF_SetByMask));
	const int32 NumScenarios = GScenarios.Num();

	TArray<FLinearColor> ResultRDG;
	ResultRDG.SetNumZeroed(NumScenarios);
	TArray<TStrongObjectPtr<UTexture2D>> CleanPlates;
	TArray<uint8> MetadataPreserved;
	MetadataPreserved.SetNumZeroed(NumScenarios);

	TArray<FCompositePassColorKeyerProxy> Proxies;
	Proxies.Reserve(NumScenarios);
	for (int32 i = 0; i < NumScenarios; ++i)
	{
		const FColorKeyerScenario& S = GScenarios[i];
		FCompositePassColorKeyerProxy Proxy(GetDefaultInputDeclArray());
		Proxy.ScreenType              = S.ScreenType;
		Proxy.KeyColor                = S.KeyColor;
		Proxy.Params0                 = FVector4f(S.RedWeight, S.GreenWeight, S.BlueWeight, 0.0f);
		Proxy.Params1                 = FVector4f(S.AlphaMin, S.AlphaMax, 0.0f, 0.0f);
		Proxy.Visualization           = ECompositeColorKeyerVisualization::Key;
		Proxy.bPreserveVignetteAfterKey = false;
		Proxy.DenoiseMethod           = ECompositeDenoiseMethod::None;
		Proxy.bDespillOnly            = S.bDespillOnly;
		Proxy.bInvertAlpha            = S.bInvertAlpha;
		Proxy.bInputIsPremultiplied    = S.bInputIsPremultiplied;
		if (S.bUseCleanPlate)
		{
			TArray<FLinearColor> Pixels;
			Pixels.Init(S.KeyColor, GTestViewSize.X * GTestViewSize.Y);
			UTexture2D* Texture = UTexture2D::CreateTransient(GTestViewSize.X, GTestViewSize.Y, PF_A32B32G32R32F, NAME_None,
				TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Pixels.GetData()), Pixels.Num() * sizeof(FLinearColor)));
			UTEST_NOT_NULL(TEXT("Clean plate texture"), Texture);
			CleanPlates.Emplace(Texture);
			Texture->SRGB = false;
			Texture->UpdateResource();
			Proxy.CleanPlateWeakPtr = Texture;
			Proxy.KeyColor = FLinearColor::Red; // Prove the plate, not this fallback, drives the key.
		}
		Proxies.Emplace(MoveTemp(Proxy));
	}

	FlushRenderingCommands();
	FCompositeTestView TestView;
	DispatchAndWait(TestView.Get(),
		[&ResultRDG, &MetadataPreserved, NumScenarios, Proxies = MoveTemp(Proxies)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
		{
			const FIntRect PixelRect(0, 0, GTestViewSize.X, GTestViewSize.Y);

			for (int32 i = 0; i < NumScenarios; ++i)
			{
				const FColorKeyerScenario& S = GScenarios[i];

				const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black, ETextureCreateFlags::None);
				FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("ColorKeyerTest.Input"));

				// Output needs RenderTargetable + UAV flags.
				const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black,
					ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::UAV);
				FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("ColorKeyerTest.Output"));

				{
					FColorKeyerTestUploadParameters* Params = GraphBuilder.AllocParameters<FColorKeyerTestUploadParameters>();
					Params->InputTexture = InputTexture;

					const FLinearColor PixelValue = S.Input;
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("ColorKeyerTest.Upload[%d]", i), Params,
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
					In.Metadata.bInvertedAlpha = S.bInputInvertedAlpha;
				}
				Inputs.OverrideOutput = FScreenPassRenderTarget{
					FScreenPassTexture{ OutputTexture, PixelRect }, ERenderTargetLoadAction::ENoAction };

				FPassContext PassContext;
				PassContext.OutputViewRect = PixelRect;

				if (S.bChainKeyer)
				{
					const FScreenPassRenderTarget FinalOutput = Inputs.OverrideOutput;
					Inputs.OverrideOutput = {};
					FPassTexture FirstKey = Proxies[i].Add(GraphBuilder, View, Inputs, PassContext);
					Inputs.GetInputs()[0] = MoveTemp(FirstKey);
					Inputs.OverrideOutput = FinalOutput;
				}
				const FPassTexture Keyed = Proxies[i].Add(GraphBuilder, View, Inputs, PassContext);
				MetadataPreserved[i] = Keyed.Metadata == Inputs[0].Metadata;

				{
					FColorKeyerTestDownloadParameters* Params = GraphBuilder.AllocParameters<FColorKeyerTestDownloadParameters>();
					Params->OutputTexture = OutputTexture;

					FLinearColor* ResultPtr = &ResultRDG[i];
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("ColorKeyerTest.Download[%d]", i), Params,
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

	constexpr float Tolerance = 1e-4f;
	for (int32 i = 0; i < NumScenarios; ++i)
	{
		const FColorKeyerScenario& S = GScenarios[i];
		FLinearColor Expected = S.Expected;
		if (!bUseChromaProjection && S.LegacyExpected.IsSet())
		{
			Expected = S.LegacyExpected.GetValue();
		}
		UTEST_TRUE(TEXT("Resource metadata preserved"), MetadataPreserved[i] != 0);
		const FLinearColor& Actual = ResultRDG[i];

		UTEST_EQUAL_TOLERANCE(S.Label, Actual.R, Expected.R, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.G, Expected.G, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.B, Expected.B, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.A, Expected.A, Tolerance);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

// -------------------------------------------------------------------------------------------------

#if WITH_DEV_AUTOMATION_TESTS

namespace LumaKeyer  // unique name prevents symbol collision in unity builds
{

struct FLumaKeyerScenario
{
	const TCHAR* Label;
	FLinearColor  Input;
	FVector2f     LumaRange;
	bool          bInvertAlpha;
	bool          bDisplaySpaceLuminance;
	FLinearColor  Expected;  // premultiplied output
};

static const FLumaKeyerScenario GScenarios[] =
{
	// Pure black: luminance=0 → alpha=0 → fully transparent.
	{ TEXT("BlackFullRange"),         { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f }, false, false, { 0.0f,    0.0f,    0.0f,    0.0f    } },
	// Pure white: luminance=1 → alpha=1 → fully opaque. Premultiplied RGB unchanged.
	{ TEXT("WhiteFullRange"),         { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 1.0f }, false, false, { 1.0f,    1.0f,    1.0f,    1.0f    } },
	// Mid-grey (linear): luminance=0.5 → alpha=0.5 → premultiplied RGB halved.
	{ TEXT("GreyMidpoint"),           { 0.5f, 0.5f, 0.5f, 1.0f }, { 0.0f, 1.0f }, false, false, { 0.25f,   0.25f,   0.25f,   0.5f    } },
	// Dark grey below [0.4,0.6] range → alpha clamps to 0.
	{ TEXT("DarkBelowThreshold"),     { 0.2f, 0.2f, 0.2f, 1.0f }, { 0.4f, 0.6f }, false, false, { 0.0f,    0.0f,    0.0f,    0.0f    } },
	// Bright grey above [0.4,0.6] range → alpha clamps to 1. Premultiplied RGB unchanged.
	{ TEXT("BrightAboveThreshold"),   { 0.8f, 0.8f, 0.8f, 1.0f }, { 0.4f, 0.6f }, false, false, { 0.8f,    0.8f,    0.8f,    1.0f    } },
	// White + inverted alpha: raw alpha=1 → inverted to 0 → premultiplied output is zero.
	{ TEXT("WhiteInverted"),          { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 1.0f }, true,  false, { 0.0f,    0.0f,    0.0f,    0.0f    } },
	// Mid-grey with display-space luminance: LinearToSrgb(0.5)≈0.73536 → luma≈0.73536 → alpha≈0.73536.
	// Premultiplied: RGB = 0.5 * 0.73536 ≈ 0.36768. Verifies the LinearToSrgb path in the shader.
	{ TEXT("GreyMidpointDisplaySpace"),{ 0.5f, 0.5f, 0.5f, 1.0f }, { 0.0f, 1.0f }, false, true,  { 0.36768f, 0.36768f, 0.36768f, 0.73536f } },
};

}  // namespace LumaKeyer

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeLumaKeyerPassTest, "Composite.UnitTests.LumaKeyerPass",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeLumaKeyerPassTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace LumaKeyer;

	const int32 NumScenarios = UE_ARRAY_COUNT(GScenarios);

	TArray<FLinearColor> ResultRDG;
	ResultRDG.SetNumZeroed(NumScenarios);

	TArray<FCompositePassColorKeyerProxy> Proxies;
	Proxies.Reserve(NumScenarios);
	for (int32 i = 0; i < NumScenarios; ++i)
	{
		const FLumaKeyerScenario& S = GScenarios[i];
		FCompositePassColorKeyerProxy Proxy(GetDefaultInputDeclArray());
		Proxy.KeyerMode              = ECompositeColorKeyerMode::Luma;
		// Pack LumaRange into Params1.xy — same packing GetProxy() uses for luma mode.
		Proxy.Params1                = FVector4f(S.LumaRange.X, S.LumaRange.Y, 0.0f, 0.0f);
		Proxy.Visualization          = ECompositeColorKeyerVisualization::Key;
		Proxy.bInvertAlpha           = S.bInvertAlpha;
		Proxy.bDisplaySpaceLuminance = S.bDisplaySpaceLuminance;
		Proxies.Emplace(MoveTemp(Proxy));
	}

	FCompositeTestView TestView;
	DispatchAndWait(TestView.Get(),
		[&ResultRDG, NumScenarios, Proxies = MoveTemp(Proxies)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
		{
			const FIntRect PixelRect(0, 0, GTestViewSize.X, GTestViewSize.Y);

			for (int32 i = 0; i < NumScenarios; ++i)
			{
				const FLumaKeyerScenario& S = GScenarios[i];

				const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black, ETextureCreateFlags::None);
				FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("LumaKeyerTest.Input"));

				const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black,
					ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::UAV);
				FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("LumaKeyerTest.Output"));

				{
					FColorKeyerTestUploadParameters* Params = GraphBuilder.AllocParameters<FColorKeyerTestUploadParameters>();
					Params->InputTexture = InputTexture;

					const FLinearColor PixelValue = S.Input;
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("LumaKeyerTest.Upload[%d]", i), Params,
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

				Proxies[i].Add(GraphBuilder, View, Inputs, PassContext);

				{
					FColorKeyerTestDownloadParameters* Params = GraphBuilder.AllocParameters<FColorKeyerTestDownloadParameters>();
					Params->OutputTexture = OutputTexture;

					FLinearColor* ResultPtr = &ResultRDG[i];
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("LumaKeyerTest.Download[%d]", i), Params,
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

	constexpr float Tolerance = 1e-4f;
	for (int32 i = 0; i < NumScenarios; ++i)
	{
		const FLumaKeyerScenario& S = GScenarios[i];
		const FLinearColor& Expected = S.Expected;
		const FLinearColor& Actual   = ResultRDG[i];

		UTEST_EQUAL_TOLERANCE(S.Label, Actual.R, Expected.R, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.G, Expected.G, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.B, Expected.B, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.A, Expected.A, Tolerance);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

} // namespace UE::Composite::Tests
