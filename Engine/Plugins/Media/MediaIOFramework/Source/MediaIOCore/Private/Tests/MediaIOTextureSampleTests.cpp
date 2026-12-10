// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaIOCoreTextureSampleBase.h"
#include "MediaShaders.h"
#include "Misc/AutomationTest.h"

namespace UE::MediaIOTests
{
	class FTestMediaIOTextureSample : public FMediaIOCoreTextureSampleBase
	{
	public:
		FTestMediaIOTextureSample(EMediaTextureSampleFormat InFormat, const UE::Color::FColorSpace& InColorSpace)
			: ColorSpace(InColorSpace)
		{
			SampleFormat = InFormat;
		}

		virtual const UE::Color::FColorSpace& GetSourceColorSpace() const override
		{
			return ColorSpace;
		}

		const FMatrix& GetSelectedYUVToRGBMatrix() const
		{
			return GetYUVToRGBMatrix();
		}

	private:
		UE::Color::FColorSpace ColorSpace;
	};

	FVector4f TransformYUVForShader(const FMatrix44f& Matrix, const FVector4f& Value)
	{
		return FVector4f(
			Matrix.M[0][0] * Value.X + Matrix.M[0][1] * Value.Y + Matrix.M[0][2] * Value.Z + Matrix.M[0][3] * Value.W,
			Matrix.M[1][0] * Value.X + Matrix.M[1][1] * Value.Y + Matrix.M[1][2] * Value.Z + Matrix.M[1][3] * Value.W,
			Matrix.M[2][0] * Value.X + Matrix.M[2][1] * Value.Y + Matrix.M[2][2] * Value.Z + Matrix.M[2][3] * Value.W,
			Matrix.M[3][0] * Value.X + Matrix.M[3][1] * Value.Y + Matrix.M[3][2] * Value.Z + Matrix.M[3][3] * Value.W);
	}

	void TestNeutralBlackAndWhite(FAutomationTestBase& Test, const FMatrix44f& Transform, const TCHAR* ColorSpaceName)
	{
		const FVector4f Black(64.0f / 1023.0f, 512.0f / 1023.0f, 512.0f / 1023.0f, 1.0f);
		const FVector4f White(940.0f / 1023.0f, 512.0f / 1023.0f, 512.0f / 1023.0f, 1.0f);
		const FVector4f BlackRGB = TransformYUVForShader(Transform, Black);
		const FVector4f WhiteRGB = TransformYUVForShader(Transform, White);

		Test.TestTrue(FString::Printf(TEXT("v210 %s neutral black maps to zero red"), ColorSpaceName), FMath::IsNearlyEqual(BlackRGB.X, 0.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("v210 %s neutral black maps to zero green"), ColorSpaceName), FMath::IsNearlyEqual(BlackRGB.Y, 0.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("v210 %s neutral black maps to zero blue"), ColorSpaceName), FMath::IsNearlyEqual(BlackRGB.Z, 0.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("v210 %s neutral white maps to one red"), ColorSpaceName), FMath::IsNearlyEqual(WhiteRGB.X, 1.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("v210 %s neutral white maps to one green"), ColorSpaceName), FMath::IsNearlyEqual(WhiteRGB.Y, 1.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("v210 %s neutral white maps to one blue"), ColorSpaceName), FMath::IsNearlyEqual(WhiteRGB.Z, 1.0f, 1.0e-5f));
	}

	void TestNarrowRangeMatrixPacking(
		FAutomationTestBase& Test,
		double CodeStep,
		const TCHAR* PackingName)
	{
		const FMatrix Rec709Matrix = MediaShaders::MakeNarrowRange10BitYuvToRgb(MediaShaders::YuvToRgbRec709Unscaled, CodeStep);
		const FMatrix Rec2020Matrix = MediaShaders::MakeNarrowRange10BitYuvToRgb(MediaShaders::YuvToRgbRec2020Unscaled, CodeStep);
		const float LumaScale = static_cast<float>(1.0 / (876.0 * CodeStep));
		const float ChromaScale = static_cast<float>(1.0 / (896.0 * CodeStep));
		const float BlackCode = static_cast<float>(64.0 * CodeStep);
		const float WhiteCode = static_cast<float>(940.0 * CodeStep);
		const float ChromaCode = static_cast<float>(512.0 * CodeStep);
		const FVector4f Black(BlackCode, ChromaCode, ChromaCode, 1.0f);
		const FVector4f White(WhiteCode, ChromaCode, ChromaCode, 1.0f);
		const FVector Offset(BlackCode, ChromaCode, ChromaCode);
		FMatrix Pre = FMatrix::Identity;
		Pre.M[0][3] = -Offset.X;
		Pre.M[1][3] = -Offset.Y;
		Pre.M[2][3] = -Offset.Z;
		const FMatrix44f Rec709Transform(Rec709Matrix * Pre);
		const FMatrix44f Rec2020Transform(Rec2020Matrix * Pre);

		Test.TestTrue(FString::Printf(TEXT("%s Rec.709 luma scale preserves its unscaled basis"), PackingName), FMath::IsNearlyEqual(Rec709Matrix.M[0][0], MediaShaders::YuvToRgbRec709Unscaled.M[0][0] * LumaScale, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("%s Rec.709 Cr scale preserves its unscaled basis"), PackingName), FMath::IsNearlyEqual(Rec709Matrix.M[0][2], MediaShaders::YuvToRgbRec709Unscaled.M[0][2] * ChromaScale, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("%s Rec.2020 Cr scale preserves its unscaled basis"), PackingName), FMath::IsNearlyEqual(Rec2020Matrix.M[0][2], MediaShaders::YuvToRgbRec2020Unscaled.M[0][2] * ChromaScale, 1.0e-5f));

		const FVector4f Rec709BlackRGB = TransformYUVForShader(Rec709Transform, Black);
		const FVector4f Rec709WhiteRGB = TransformYUVForShader(Rec709Transform, White);
		const FVector4f Rec2020BlackRGB = TransformYUVForShader(Rec2020Transform, Black);
		const FVector4f Rec2020WhiteRGB = TransformYUVForShader(Rec2020Transform, White);

		Test.TestTrue(FString::Printf(TEXT("%s Rec.709 narrow black is neutral"), PackingName), FMath::IsNearlyEqual(Rec709BlackRGB.X, 0.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec709BlackRGB.Y, 0.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec709BlackRGB.Z, 0.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("%s Rec.709 narrow white is neutral"), PackingName), FMath::IsNearlyEqual(Rec709WhiteRGB.X, 1.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec709WhiteRGB.Y, 1.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec709WhiteRGB.Z, 1.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("%s Rec.2020 narrow black is neutral"), PackingName), FMath::IsNearlyEqual(Rec2020BlackRGB.X, 0.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec2020BlackRGB.Y, 0.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec2020BlackRGB.Z, 0.0f, 1.0e-5f));
		Test.TestTrue(FString::Printf(TEXT("%s Rec.2020 narrow white is neutral"), PackingName), FMath::IsNearlyEqual(Rec2020WhiteRGB.X, 1.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec2020WhiteRGB.Y, 1.0f, 1.0e-5f) && FMath::IsNearlyEqual(Rec2020WhiteRGB.Z, 1.0f, 1.0e-5f));
	}

	void TestV210Rec709Conversion(FAutomationTestBase& Test)
	{
		const FTestMediaIOTextureSample Sample(EMediaTextureSampleFormat::YUVv210, UE::Color::FColorSpace::GetSRGB());
		const FMatrix44f Transform = Sample.GetSampleToRGBMatrix();
		const FMatrix& Matrix = Sample.GetSelectedYUVToRGBMatrix();

		TestNeutralBlackAndWhite(Test, Transform, TEXT("Rec.709"));
		Test.TestTrue(TEXT("v210 Rec.709 luma uses the 10-bit legal range scale"), FMath::IsNearlyEqual(Matrix.M[0][0], 1023.0f / 876.0f, 1.0e-5f));
		Test.TestTrue(TEXT("v210 Rec.709 chroma uses the 10-bit legal range scale"), FMath::IsNearlyEqual(Matrix.M[0][2], MediaShaders::YuvToRgbRec709Unscaled.M[0][2] * (1023.0f / 896.0f), 1.0e-5f));
	}

	void TestV210Rec2020Conversion(FAutomationTestBase& Test)
	{
		const FTestMediaIOTextureSample Rec709Sample(EMediaTextureSampleFormat::YUVv210, UE::Color::FColorSpace::GetSRGB());
		const FTestMediaIOTextureSample Rec2020Sample(EMediaTextureSampleFormat::YUVv210, UE::Color::FColorSpace::GetRec2020());
		const FMatrix& Rec709Matrix = Rec709Sample.GetSelectedYUVToRGBMatrix();
		const FMatrix& Rec2020Matrix = Rec2020Sample.GetSelectedYUVToRGBMatrix();
		const FMatrix44f Rec709Transform = Rec709Sample.GetSampleToRGBMatrix();
		const FMatrix44f Rec2020Transform = Rec2020Sample.GetSampleToRGBMatrix();

		TestNeutralBlackAndWhite(Test, Rec2020Transform, TEXT("Rec.2020"));
		Test.TestTrue(TEXT("v210 Rec.2020 selection differs from Rec.709"), !FMath::IsNearlyEqual(Rec2020Matrix.M[0][2], Rec709Matrix.M[0][2], 1.0e-5f));
		Test.TestTrue(TEXT("v210 Rec.2020 sample transform differs from Rec.709"), !FMath::IsNearlyEqual(Rec2020Transform.M[0][2], Rec709Transform.M[0][2], 1.0e-5f));
		Test.TestTrue(TEXT("v210 Rec.2020 chroma uses the 10-bit legal range scale"), FMath::IsNearlyEqual(Rec2020Matrix.M[0][2], MediaShaders::YuvToRgbRec2020Unscaled.M[0][2] * (1023.0f / 896.0f), 1.0e-5f));
	}
}

DEFINE_SPEC(FMediaIOTextureSampleTests, "Plugins.MediaIO.TextureSample.YUVConversion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FMediaIOTextureSampleTests::Define()
{
	It("V210Rec709Conversion", [this]()
		{
			UE::MediaIOTests::TestV210Rec709Conversion(*this);
		});

	It("V210Rec2020Conversion", [this]()
		{
			UE::MediaIOTests::TestV210Rec2020Conversion(*this);
		});

	It("NarrowRangeV210Matrix", [this]()
		{
			UE::MediaIOTests::TestNarrowRangeMatrixPacking(
				*this,
				1.0 / 1023.0,
				TEXT("v210"));
		});

	It("NarrowRangeP216Matrix", [this]()
		{
			UE::MediaIOTests::TestNarrowRangeMatrixPacking(
				*this,
				64.0 / 65535.0,
				TEXT("P216"));
		});

	It("NarrowRange10BitDiffersFrom8BitScale", [this]()
		{
			const FMatrix EightBit = MediaShaders::YuvToRgbRec709Scaled;
			const FMatrix TenBit = MediaShaders::YuvToRgbRec709Scaled10bits;
			const float NarrowWhite = (940.0f - 64.0f) / 1023.0f;

			TestTrue(TEXT("8-bit scale undershoots v210 white"), EightBit.M[0][0] * NarrowWhite < 0.999f);
			TestTrue(TEXT("10-bit scale reaches v210 white"), FMath::IsNearlyEqual(static_cast<float>(TenBit.M[0][0]) * NarrowWhite, 1.0f, 1.0e-5f));
		});
}
