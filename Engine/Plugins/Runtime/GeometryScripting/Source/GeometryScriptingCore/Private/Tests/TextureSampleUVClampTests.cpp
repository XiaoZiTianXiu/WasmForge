// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/TextureMapFunctions.h"
#include "Image/ImageBuilder.h"
#include "Misc/AutomationTest.h"

// Tests for UE-402042: texture sampling must clamp pixel indices (UV = 1, non-finite UVs)
// instead of failing fatal range checks.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptTextureSampleUVClampTest,
	"GeometryScript.Sampling.SampleTexture2DAtUVPositions.UVClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptTextureSampleUVClampTest::RunTest(const FString& Parameters)
{
	using namespace UE::Geometry;

	// Engine-level: sampling clamps UV = 1 and non-finite UVs to the pixel grid
	{
		constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
		constexpr double Inf = std::numeric_limits<double>::infinity();

		TImageBuilder<FVector4f> Image;
		Image.SetDimensions(FImageDimensions(4, 4));
		for (int32 Y = 0; Y < 4; ++Y)
		{
			for (int32 X = 0; X < 4; ++X)
			{
				Image.SetPixel(FVector2i(X, Y), FVector4f(float(X), float(Y), 0, 1));
			}
		}

		const FVector4f CornerValue = Image.NearestSampleUV<EImageTilingMethod::Clamp>(FVector2d(1.0, 1.0));
		UTEST_TRUE("UV = 1 samples the last pixel", CornerValue.X == 3.0f && CornerValue.Y == 3.0f);

		const FVector4f NaNValue = Image.NearestSampleUV<EImageTilingMethod::Clamp>(FVector2d(NaN, NaN));
		UTEST_TRUE("NaN UV samples pixel 0", NaNValue.X == 0.0f && NaNValue.Y == 0.0f);

		const FVector4f WrapNaNValue = Image.NearestSampleUV<EImageTilingMethod::Wrap>(FVector2d(NaN, 0.5));
		UTEST_TRUE("Only the NaN coordinate falls back to 0", WrapNaNValue.X == 0.0f && WrapNaNValue.Y == 2.0f);

		const FVector4f ClampInfValue = Image.NearestSampleUV<EImageTilingMethod::Clamp>(FVector2d(Inf, 0.5));
		UTEST_TRUE("Clamped +infinity samples the last pixel", ClampInfValue.X == 3.0f && ClampInfValue.Y == 2.0f);
		const FVector4f WrapInfValue = Image.NearestSampleUV<EImageTilingMethod::Wrap>(FVector2d(0.5, -Inf));
		UTEST_TRUE("Wrapped -infinity samples pixel 0", WrapInfValue.X == 2.0f && WrapInfValue.Y == 0.0f);

		const FVector4f Invalid(-1.0f, -1.0f, -1.0f, -1.0f);
		UTEST_TRUE("Bilinear sampling at NaN pixel coords returns the invalid value",
			Image.BilinearSample<float>(FVector2d(NaN, 1.0), Invalid) == Invalid);

		// UV (0, 0.5) samples between rows 1 and 2 at column 0
		const FVector4f BilinearClampNaN = Image.BilinearSampleUV<float, EImageTilingMethod::Clamp>(FVector2d(NaN, 0.5), Invalid);
		UTEST_TRUE("Bilinear clamped NaN coordinate falls back to 0", BilinearClampNaN.X == 0.0f && BilinearClampNaN.Y == 1.5f);
		const FVector4f BilinearWrapNaN = Image.BilinearSampleUV<float, EImageTilingMethod::Wrap>(FVector2d(NaN, 0.5), Invalid);
		UTEST_TRUE("Bilinear wrapped NaN coordinate gives a valid sample", BilinearWrapNaN != Invalid && FMath::IsFinite(BilinearWrapNaN.X));
		const FVector4f BilinearWrapInf = Image.BilinearSampleUV<float, EImageTilingMethod::Wrap>(FVector2d(0.5, Inf), Invalid);
		UTEST_TRUE("Bilinear wrapped infinite coordinate gives a valid sample", BilinearWrapInf != Invalid && FMath::IsFinite(BilinearWrapInf.Y));
	}

	// GeometryScript-level: sampling a texture asset at UV = 1 and NaN UVs does not crash
	{
		UTexture2D* const Texture = UTexture2D::CreateTransient(4, 4, PF_B8G8R8A8);
		// The texture reader requires uncompressed RGBA8 without generated mips when
		// there is no Source data (transient textures have none)
		Texture->CompressionSettings = TextureCompressionSettings::TC_VectorDisplacementmap;
		Texture->SRGB = false;
#if WITH_EDITORONLY_DATA
		Texture->MipGenSettings = TextureMipGenSettings::TMGS_NoMipmaps;
#endif
		FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
		FColor* const Pixels = static_cast<FColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		for (int32 PixelIdx = 0; PixelIdx < 16; ++PixelIdx)
		{
			Pixels[PixelIdx] = FColor(static_cast<uint8>(PixelIdx * 16), 0, 0, 255);
		}
		Mip.BulkData.Unlock();
		Texture->UpdateResource();

		FGeometryScriptUVList UVList;
		UVList.Reset();
		// The NaN UV should sample like the UV after it, with the NaN coordinate replaced by 0
		UVList.List->Append({ FVector2D(1.0, 1.0), FVector2D(std::numeric_limits<double>::quiet_NaN(), 0.5), FVector2D(0.0, 0.5) });

		FGeometryScriptSampleTextureOptions SampleOptions;
		SampleOptions.SamplingMethod = EGeometryScriptPixelSamplingMethod::Nearest;
		SampleOptions.bWrap = false;

		UGeometryScriptDebug* const Debug = NewObject<UGeometryScriptDebug>();
		FGeometryScriptColorList ColorList;
		UGeometryScriptLibrary_TextureMapFunctions::SampleTexture2DAtUVPositions(UVList, Texture, SampleOptions, ColorList, Debug);

		UTEST_EQUAL("No errors were reported", Debug->Messages.Num(), 0);
		UTEST_EQUAL("One color per UV", ColorList.List->Num(), 3);
		for (const FLinearColor& Color : *ColorList.List)
		{
			UTEST_TRUE("Sampled color is finite", FMath::IsFinite(Color.R));
		}
		UTEST_EQUAL("NaN UV coordinate samples as 0", (*ColorList.List)[1], (*ColorList.List)[2]);

		SampleOptions.SamplingMethod = EGeometryScriptPixelSamplingMethod::Bilinear;
		FGeometryScriptColorList BilinearColorList;
		UGeometryScriptLibrary_TextureMapFunctions::SampleTexture2DAtUVPositions(UVList, Texture, SampleOptions, BilinearColorList, Debug);
		UTEST_EQUAL("Bilinear sampling reported no errors", Debug->Messages.Num(), 0);
		UTEST_EQUAL("One bilinear color per UV", BilinearColorList.List->Num(), 3);
		for (const FLinearColor& Color : *BilinearColorList.List)
		{
			UTEST_TRUE("Bilinear sampled color is finite", FMath::IsFinite(Color.R));
		}
		UTEST_EQUAL("Bilinear NaN UV coordinate samples as 0", (*BilinearColorList.List)[1], (*BilinearColorList.List)[2]);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
