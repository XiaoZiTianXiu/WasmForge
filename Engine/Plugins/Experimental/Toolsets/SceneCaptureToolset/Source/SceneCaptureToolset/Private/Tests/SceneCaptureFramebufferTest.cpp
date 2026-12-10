// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureFramebuffer.h"

#include "Engine/TextureRenderTarget2D.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HDRHelper.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Modules/ModuleManager.h"
#include "PixelFormat.h"
#include "RHITypes.h"
#include "TextureResource.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	float EncodePQForTest(float Nits)
	{
		const double Luminance = FMath::Pow(static_cast<double>(Nits) / 10000.0, 2610.0 / 16384.0);
		return static_cast<float>(FMath::Pow(
			(3424.0 / 4096.0 + 2413.0 / 128.0 * Luminance) / (1.0 + 2392.0 / 128.0 * Luminance),
			2523.0 / 32.0));
	}

	bool ReadHDRTestTarget(EPixelFormat Format, FLinearColor ClearColor, TArray<FLinearColor>& OutPixels)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>();
		Target->ClearColor = ClearColor;
		Target->InitCustomFormat(4, 4, Format, true);
		Target->UpdateResourceImmediate(true);
		return Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(
			OutPixels, FReadSurfaceDataFlags(RCM_MinMax));
	}
}

BEGIN_DEFINE_SPEC(FSceneCaptureFramebufferSpec, "AIAssistant.Toolsets.SceneCaptureFramebuffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FSceneCaptureFramebufferSpec)

void FSceneCaptureFramebufferSpec::Define()
{
	It(TEXT("ConvertsScRGBToSRGB"), [this]()
	{
		for (EDisplayOutputFormat Format : { EDisplayOutputFormat::HDR_scRGB, EDisplayOutputFormat::HDR_ACES_2000nit_ScRGB_DEPRECATED })
		{
			TArray<FLinearColor> Input = { FLinearColor(0.18f, 0.5f, 1.0f, 1.0f) };
			TArray<FColor> Output;
			if (TestTrue(TEXT("ScRGB_Converted"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(Input, FIntPoint(1, 1), Format, Output)))
			{
				TestEqual(TEXT("ScRGB_StandardSRGBQuantization"), Output[0], FColor(118, 188, 255, 255));
			}
		}
	});

	It(TEXT("DecodesPQUsingScreenshotLuminanceUnits"), [this]()
	{
		for (EDisplayOutputFormat Format : { EDisplayOutputFormat::HDR_ST2084, EDisplayOutputFormat::HDR_ACES_2000nit_ST2084_DEPRECATED })
		{
			TArray<FLinearColor> Input;
			for (float Nits : { 0.0f, 14.4f, 80.0f, 1000.0f })
			{
				const float PQ = EncodePQForTest(Nits);
				Input.Add(FLinearColor(PQ, PQ, PQ, 1.0f));
			}
			TArray<FColor> Output;
			if (!TestTrue(TEXT("PQ_Converted"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(Input, FIntPoint(4, 1), Format, Output)))
			{
				continue;
			}
			TestEqual(TEXT("PQ_Black"), Output[0], FColor::Black);
			TestTrue(TEXT("PQ_Grey"), FMath::Abs(static_cast<int32>(Output[1].R) - 118) <= 1);
			TestEqual(TEXT("PQ_ScRGBWhite80Nits"), Output[2], FColor::White);
			TestEqual(TEXT("PQ_HighlightClipped"), Output[3], FColor::White);
		}
	});

	It(TEXT("ConvertsPQPrimariesToSRGB"), [this]()
	{
		TArray<FLinearColor> Input = { FLinearColor(EncodePQForTest(8.0f), 0.0f, 0.0f, 1.0f) };
		TArray<FColor> Output;
		if (TestTrue(TEXT("PQPrimary_Converted"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
			Input, FIntPoint(1, 1), EDisplayOutputFormat::HDR_ST2084, Output)))
		{
			// Rec2020 red maps to about 1.6605 times sRGB red, with negative green/blue.
			const FColor Expected = FLinearColor(0.16605f, 0.0f, 0.0f, 1.0f).ToFColorSRGB();
			TestTrue(TEXT("PQPrimary_Red"), FMath::Abs(static_cast<int32>(Output[0].R) - Expected.R) <= 1);
			TestEqual(TEXT("PQPrimary_GreenClipped"), Output[0].G, static_cast<uint8>(0));
			TestEqual(TEXT("PQPrimary_BlueClipped"), Output[0].B, static_cast<uint8>(0));
		}
	});

	It(TEXT("DoesNotNormalizeAgainstOtherPixels"), [this]()
	{
		TArray<FLinearColor> Single = { FLinearColor(0.18f, 0.5f, 0.25f, 1.0f) };
		TArray<FLinearColor> WithHighlight = Single;
		WithHighlight.Add(FLinearColor(20.0f, 100.0f, -3.0f, 1.0f));
		TArray<FColor> SingleOutput;
		TArray<FColor> HighlightOutput;
		if (TestTrue(TEXT("Normalization_Single"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
			Single, FIntPoint(1, 1), EDisplayOutputFormat::HDR_scRGB, SingleOutput))
			&& TestTrue(TEXT("Normalization_Highlight"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
				WithHighlight, FIntPoint(2, 1), EDisplayOutputFormat::HDR_scRGB, HighlightOutput)))
		{
			TestEqual(TEXT("Normalization_UnchangedPixel"), HighlightOutput[0], SingleOutput[0]);
			TestEqual(TEXT("Normalization_ClippedChannels"), HighlightOutput[1], FColor(255, 255, 0, 255));
		}
	});

	It(TEXT("RejectsUnknownEncodingAndInvalidDimensions"), [this]()
	{
		TArray<FLinearColor> Input = { FLinearColor::White };
		TArray<FColor> Output = { FColor::Red };
		TestFalse(TEXT("UnknownEncoding_Rejected"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
			Input, FIntPoint(1, 1), EDisplayOutputFormat::HDR_LinearEXR, Output));
		TestTrue(TEXT("UnknownEncoding_NoPixels"), Output.IsEmpty());
		TestFalse(TEXT("BadDimensions_Rejected"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
			Input, FIntPoint(2, 1), EDisplayOutputFormat::HDR_scRGB, Output));
		TestTrue(TEXT("BadDimensions_NoPixels"), Output.IsEmpty());
		TestFalse(TEXT("SDRNotMisclassifiedAsHDR"), UE::SceneCaptureToolset::IsSupportedHDRFramebufferFormat(EDisplayOutputFormat::SDR_sRGB));
	});

	It(TEXT("PreservesPQGPUReadback"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}
		const float PQ = EncodePQForTest(14.4f);
		TArray<FLinearColor> Input;
		if (!TestTrue(TEXT("PQReadback_Read"), ReadHDRTestTarget(PF_A2B10G10R10, FLinearColor(PQ, PQ, PQ, 1.0f), Input))
			|| !TestEqual(TEXT("PQReadback_Size"), Input.Num(), 16))
		{
			return;
		}
		TestTrue(TEXT("PQReadback_EncodedValuePreserved"), FMath::IsNearlyEqual(Input[0].R, PQ, 1.0f / 1023.0f));
		TArray<FColor> Output;
		if (TestTrue(TEXT("PQReadback_Converted"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
			Input, FIntPoint(4, 4), EDisplayOutputFormat::HDR_ST2084, Output)))
		{
			TestTrue(TEXT("PQReadback_SRGBGrey"), FMath::Abs(static_cast<int32>(Output[0].R) - 118) <= 2);
		}
	});

	It(TEXT("PreservesScRGBGPUReadback"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}
		TArray<FLinearColor> Input;
		if (!TestTrue(TEXT("ScRGBReadback_Read"), ReadHDRTestTarget(PF_FloatRGBA, FLinearColor(4.0f, 0.18f, -0.25f, 1.0f), Input))
			|| !TestEqual(TEXT("ScRGBReadback_Size"), Input.Num(), 16))
		{
			return;
		}
		TestEqual(TEXT("ScRGBReadback_HighlightPreserved"), Input[0].R, 4.0f);
		TestEqual(TEXT("ScRGBReadback_NegativePreserved"), Input[0].B, -0.25f);
		TArray<FColor> Output;
		if (TestTrue(TEXT("ScRGBReadback_Converted"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
			Input, FIntPoint(4, 4), EDisplayOutputFormat::HDR_scRGB, Output)))
		{
			TestEqual(TEXT("ScRGBReadback_HighlightClipped"), Output[0].R, static_cast<uint8>(255));
			TestTrue(TEXT("ScRGBReadback_Grey"), FMath::Abs(static_cast<int32>(Output[0].G) - 118) <= 1);
			TestEqual(TEXT("ScRGBReadback_NegativeClipped"), Output[0].B, static_cast<uint8>(0));
		}
	});

	It(TEXT("EncodesConvertedPixelsAsOpaquePNG"), [this]()
	{
		TArray<FLinearColor> Input = { FLinearColor(0.18f, 0.5f, 1.0f, 0.25f) };
		TArray<FColor> Output;
		if (!TestTrue(TEXT("HDRPNG_Converted"), UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(
			Input, FIntPoint(1, 1), EDisplayOutputFormat::HDR_scRGB, Output)))
		{
			return;
		}
		FToolsetImage Image;
		if (!TestTrue(TEXT("HDRPNG_Encoded"), Image.SetFromImageView(FImageView(Output.GetData(), 1, 1), true)))
		{
			return;
		}
		TArray<uint8> Compressed;
		FBase64::Decode(Image.Data, Compressed);
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		if (!TestTrue(TEXT("HDRPNG_Wrapper"), Wrapper.IsValid())
			|| !TestTrue(TEXT("HDRPNG_Decoded"), Wrapper->SetCompressed(Compressed.GetData(), Compressed.Num())))
		{
			return;
		}
		TArray<uint8> Raw;
		if (TestTrue(TEXT("HDRPNG_Raw"), Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
			&& TestEqual(TEXT("HDRPNG_ByteCount"), Raw.Num(), 4))
		{
			TestEqual(TEXT("HDRPNG_Blue"), Raw[0], static_cast<uint8>(255));
			TestEqual(TEXT("HDRPNG_Green"), Raw[1], static_cast<uint8>(188));
			TestEqual(TEXT("HDRPNG_Red"), Raw[2], static_cast<uint8>(118));
			TestEqual(TEXT("HDRPNG_Alpha"), Raw[3], static_cast<uint8>(255));
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
