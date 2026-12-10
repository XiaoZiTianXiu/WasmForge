// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ElectraTextureSample.h"

#include "MediaDecoderOutput.h"
#include "MediaVideoDecoderOutput.h"
#include "Misc/AutomationTest.h"

namespace UE::ElectraSamplesTests
{
	class FTestColorimetry : public IVideoDecoderColorimetry
	{
	public:
		FTestColorimetry(uint8 InColorPrimaries, uint8 InMatrixCoefficients, bool bInFullRange)
		{
			Definition.ColourPrimaries = InColorPrimaries;
			Definition.TransferCharacteristics = 1;
			Definition.MatrixCoefficients = InMatrixCoefficients;
			Definition.VideoFullRangeFlag = bInFullRange ? 1 : 0;
		}

		virtual const FMPEGDefinition* GetMPEGDefinition() const override
		{
			return &Definition;
		}

	private:
		FMPEGDefinition Definition;
	};

	class FTestElectraTextureSample : public IElectraTextureSampleBase
	{
	public:
		virtual const void* GetBuffer() override
		{
			return nullptr;
		}

		virtual uint32 GetStride() const override
		{
			return 0;
		}

		virtual EMediaTextureSampleFormat GetFormat() const override
		{
			return EMediaTextureSampleFormat::Undefined;
		}

#if WITH_ENGINE
		virtual FRHITexture* GetTexture() const override
		{
			return nullptr;
		}
#endif
	};

	FVector4f TransformYUVForShader(const FMatrix44f& Matrix, const FVector4f& Value)
	{
		return FVector4f(
			Matrix.M[0][0] * Value.X + Matrix.M[0][1] * Value.Y + Matrix.M[0][2] * Value.Z + Matrix.M[0][3] * Value.W,
			Matrix.M[1][0] * Value.X + Matrix.M[1][1] * Value.Y + Matrix.M[1][2] * Value.Z + Matrix.M[1][3] * Value.W,
			Matrix.M[2][0] * Value.X + Matrix.M[2][1] * Value.Y + Matrix.M[2][2] * Value.Z + Matrix.M[2][3] * Value.W,
			Matrix.M[3][0] * Value.X + Matrix.M[3][1] * Value.Y + Matrix.M[3][2] * Value.Z + Matrix.M[3][3] * Value.W);
	}

	Electra::FParamDict MakeSampleParameters(EPixelFormat PixelFormat, uint8 ColorPrimaries, uint8 MatrixCoefficients, bool bFullRange = false)
	{
		Electra::FParamDict Parameters;
		TSharedPtr<FTestColorimetry, ESPMode::ThreadSafe> Colorimetry = MakeShared<FTestColorimetry, ESPMode::ThreadSafe>(ColorPrimaries, MatrixCoefficients, bFullRange);
		Parameters.Set(IDecoderOutputOptionNames::PTS, Electra::FVariantValue(Electra::FTimeValue()));
		Parameters.Set(IDecoderOutputOptionNames::Duration, Electra::FVariantValue(Electra::FTimeValue()));
		Parameters.Set(IDecoderOutputOptionNames::Width, Electra::FVariantValue(int64{ 1 }));
		Parameters.Set(IDecoderOutputOptionNames::Height, Electra::FVariantValue(int64{ 1 }));
		Parameters.Set(IDecoderOutputOptionNames::AspectRatio, Electra::FVariantValue(1.0));
		Parameters.Set(IDecoderOutputOptionNames::PixelFormat, Electra::FVariantValue(static_cast<int64>(PixelFormat)));
		Parameters.Set(IDecoderOutputOptionNames::Colorimetry, Electra::FVariantValue(Colorimetry));
		return Parameters;
	}

	void TestNeutralEndpoints(
		FAutomationTestBase& Test,
		const FMatrix44f& Transform,
		const FVector4f& Black,
		const FVector4f& White,
		const TCHAR* FormatName)
	{
		const FVector4f BlackRGB = TransformYUVForShader(Transform, Black);
		const FVector4f WhiteRGB = TransformYUVForShader(Transform, White);

		Test.TestTrue(FString::Printf(TEXT("%s neutral black maps to zero"), FormatName),
			FMath::IsNearlyZero(BlackRGB.X, 1.0e-5f) && FMath::IsNearlyZero(BlackRGB.Y, 1.0e-5f) && FMath::IsNearlyZero(BlackRGB.Z, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("%s neutral white maps to one"), FormatName),
			FMath::IsNearlyEqual(WhiteRGB.X, 1.0f, 1.0e-5f) && FMath::IsNearlyEqual(WhiteRGB.Y, 1.0f, 1.0e-5f) && FMath::IsNearlyEqual(WhiteRGB.Z, 1.0f, 1.0e-5f));
	}

	void TestP010Conversion(FAutomationTestBase& Test, uint8 ColorPrimaries, uint8 MatrixCoefficients, const TCHAR* ColorSpaceName)
	{
		FTestElectraTextureSample Sample;
		Sample.InitializeCommon(MakeSampleParameters(PF_P010, ColorPrimaries, MatrixCoefficients));

		const FVector4f Black(4096.0f / 65535.0f, 32768.0f / 65535.0f, 32768.0f / 65535.0f, 1.0f);
		const FVector4f White(60160.0f / 65535.0f, 32768.0f / 65535.0f, 32768.0f / 65535.0f, 1.0f);
		TestNeutralEndpoints(Test, Sample.GetSampleToRGBMatrix(), Black, White, *FString::Printf(TEXT("P010 %s"), ColorSpaceName));
	}

	void TestNormalized10BitConversion(FAutomationTestBase& Test)
	{
		FTestElectraTextureSample Sample;
		Sample.InitializeCommon(MakeSampleParameters(PF_A2B10G10R10, 1, 1));

		const FVector4f Black(64.0f / 1023.0f, 512.0f / 1023.0f, 512.0f / 1023.0f, 1.0f);
		const FVector4f White(940.0f / 1023.0f, 512.0f / 1023.0f, 512.0f / 1023.0f, 1.0f);
		TestNeutralEndpoints(Test, Sample.GetSampleToRGBMatrix(), Black, White, TEXT("normalized 10-bit"));
	}

	void TestPlanar10BitConversion(FAutomationTestBase& Test)
	{
		FTestElectraTextureSample Sample;
		FElectraTextureSampleYUVAPlaneDesc PlaneDesc;
		PlaneDesc.Planes[0].BitDepth = 10;
		PlaneDesc.Planes[0].ScaleFactor = 64.0f;
		Sample.SetYUVAPlaneDesc(MakeShared<IElectraTextureSampleBase::FYUVASourcePlaneTextures, ESPMode::ThreadSafe>(), PlaneDesc);
		Sample.InitializeCommon(MakeSampleParameters(PF_Unknown, 1, 1));

		const FVector4f Black(64.0f / 65535.0f, 512.0f / 65535.0f, 512.0f / 65535.0f, 1.0f);
		const FVector4f White(940.0f / 65535.0f, 512.0f / 65535.0f, 512.0f / 65535.0f, 1.0f);
		TestNeutralEndpoints(Test, Sample.GetSampleToRGBMatrix(), Black, White, TEXT("planar 10-bit"));
	}

	void TestFullRangeP010Conversion(FAutomationTestBase& Test)
	{
		FTestElectraTextureSample Sample;
		Sample.InitializeCommon(MakeSampleParameters(PF_P010, 1, 1, true));

		const FVector4f Black(0.0f, 32768.0f / 65535.0f, 32768.0f / 65535.0f, 1.0f);
		const FVector4f White(65472.0f / 65535.0f, 32768.0f / 65535.0f, 32768.0f / 65535.0f, 1.0f);
		TestNeutralEndpoints(Test, Sample.GetSampleToRGBMatrix(), Black, White, TEXT("full-range P010"));
	}

	void TestFullRangePlanar10BitConversion(FAutomationTestBase& Test)
	{
		FTestElectraTextureSample Sample;
		FElectraTextureSampleYUVAPlaneDesc PlaneDesc;
		PlaneDesc.Planes[0].BitDepth = 10;
		PlaneDesc.Planes[0].ScaleFactor = 64.0f;
		Sample.SetYUVAPlaneDesc(MakeShared<IElectraTextureSampleBase::FYUVASourcePlaneTextures, ESPMode::ThreadSafe>(), PlaneDesc);
		Sample.InitializeCommon(MakeSampleParameters(PF_Unknown, 1, 1, true));

		const FVector4f Black(0.0f, 512.0f / 65535.0f, 512.0f / 65535.0f, 1.0f);
		const FVector4f White(1023.0f / 65535.0f, 512.0f / 65535.0f, 512.0f / 65535.0f, 1.0f);
		TestNeutralEndpoints(Test, Sample.GetSampleToRGBMatrix(), Black, White, TEXT("full-range planar 10-bit"));
	}
}

DEFINE_SPEC(FElectraTextureSampleTests, "Plugins.Electra.TextureSample.YUVConversion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FElectraTextureSampleTests::Define()
{
	It("P010Rec709Conversion", [this]()
		{
			UE::ElectraSamplesTests::TestP010Conversion(*this, 1, 1, TEXT("Rec.709"));
		});

	It("P010Rec2020Conversion", [this]()
		{
			UE::ElectraSamplesTests::TestP010Conversion(*this, 9, 9, TEXT("Rec.2020"));
		});

	It("Normalized10BitConversion", [this]()
		{
			UE::ElectraSamplesTests::TestNormalized10BitConversion(*this);
		});

	It("Planar10BitConversion", [this]()
		{
			UE::ElectraSamplesTests::TestPlanar10BitConversion(*this);
		});

	It("FullRangeP010Conversion", [this]()
		{
			UE::ElectraSamplesTests::TestFullRangeP010Conversion(*this);
		});

	It("FullRangePlanar10BitConversion", [this]()
		{
			UE::ElectraSamplesTests::TestFullRangePlanar10BitConversion(*this);
		});
}
