// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "ColorManagement/TransferFunctions.h"
#include "ImageCore.h"
#include "Math/Float16Color.h"
#include "SampleConverter/TmvMediaFrameMipImageBuffer.h"
#include "SampleConverter/TmvMediaFrameMipMemoryBuffer.h"
#include "Transcoder/TmvMediaFrameConvert.h"

namespace UE::TmvMedia::Tests
{
	/**
	 * A planar YUV integer frame, sRGB encoded with the full range Rec709 matrix, like the APV encoder requests. Its chroma
	 * planes are subsampled by the given ratio in both directions.
	 */
	static FTmvMediaFrameMipInfo MakeYuvMipInfo(int32 InWidth, int32 InHeight, uint8 InBitDepth, UE::Color::EEncoding InEncoding = UE::Color::EEncoding::sRGB, int32 InChromaRatio = 1)
	{
		FTmvMediaFrameMipInfo MipInfo;
		MipInfo.Width = InWidth;
		MipInfo.Height = InHeight;
		MipInfo.NumComponents = 3;
		MipInfo.ColorModel = ETmvMediaFrameColorModel::YUV;
		MipInfo.ColorInfo.Encoding = InEncoding;
		MipInfo.ColorInfo.ColorSpace = UE::Color::EColorSpace::sRGB;
		MipInfo.ColorInfo.YuvMatrix = ETmvMediaFrameColorMatrix::Rec709;
		MipInfo.ColorInfo.YuvMatrixRange = ETmvMediaFrameColorMatrixRange::Full;
		MipInfo.TileWidth = InWidth;
		MipInfo.TileHeight = InHeight;
		MipInfo.NumTiles = FIntPoint(1, 1);
		MipInfo.Layout = ETmvMediaFrameBufferLayout::ScanLine;
		for (int32 PlaneIndex = 0; PlaneIndex < 3; ++PlaneIndex)
		{
			const int32 Ratio = PlaneIndex == 0 ? 1 : InChromaRatio;
			FTmvMediaFramePlaneInfo& PlaneInfo = MipInfo.Planes.AddDefaulted_GetRef();
			PlaneInfo.NumComponents = 1;
			PlaneInfo.BitDepth = InBitDepth;
			PlaneInfo.Width = InWidth / Ratio;
			PlaneInfo.Height = InHeight / Ratio;
			PlaneInfo.Stride = PlaneInfo.Width * sizeof(uint16);
			PlaneInfo.NumLines = PlaneInfo.Height;
			PlaneInfo.WidthRatio = PlaneInfo.HeightRatio = Ratio;
			PlaneInfo.Type = ETmvMediaFrameComponentType::Int;
		}
		return MipInfo;
	}

	static double EncodeSRGBDouble(double InValue)
	{
		return InValue <= 0.0031308 ? InValue * 12.92 : 1.055 * FMath::Pow(InValue, 1.0 / 2.4) - 0.055;
	}

	/** An image whose red grows along X and green along Y, so that each pixel has its own chroma. */
	static TSharedPtr<FImage> MakeGradientImage(int32 InWidth, int32 InHeight)
	{
		TSharedPtr<FImage> Image = MakeShared<FImage>(InWidth, InHeight, 1, ERawImageFormat::RGBA16F, EGammaSpace::Linear);
		TArrayView64<FFloat16Color> Pixels = Image->AsRGBA16F();
		for (int32 Y = 0; Y < InHeight; ++Y)
		{
			for (int32 X = 0; X < InWidth; ++X)
			{
				Pixels[Y * InWidth + X] = FFloat16Color(FLinearColor((X + 1) / float(InWidth), (Y + 1) / float(InHeight), 0.25f, 1.0f));
			}
		}
		return Image;
	}
}

TEST_CLASS(FTmvMediaFrameConverterTests, "System.Plugins.TmvMedia.FrameConverter")
{
	/**
	 * Every code of a 12-bit frame must be reachable: going through half floats, which hold 11 significant bits, made
	 * every code above mid-scale odd. The grey ramp covers consecutive luma codes on both sides of mid-scale, and each
	 * code must be the nearest one to the exact value. Grey has no chroma, so both chroma planes hold the mid-scale code.
	 */
	TEST_METHOD(GreyRampConvertsToTheNearest12BitCodes)
	{
		using namespace UE::TmvMedia::Tests;
		constexpr int32 Width = 256;
		constexpr int32 Height = 2;
		constexpr uint8 BitDepth = 12;
		constexpr int32 FirstCode = 1800;
		constexpr double MaxCode = (1 << BitDepth) - 1;
		constexpr uint16 ChromaMidScale = 1 << (BitDepth - 1);

		// The expected codes are computed from the halves the source holds, not from the codes the ramp aims at, and
		// before converting: the conversion may work in place.
		TSharedPtr<FImage> Image = MakeShared<FImage>(Width, Height, 1, ERawImageFormat::RGBA16F, EGammaSpace::Linear);
		TArrayView64<FFloat16Color> Pixels = Image->AsRGBA16F();
		TArray<double> ExactLuma;
		ExactLuma.SetNum(Width * Height);
		for (int32 Index = 0; Index < Width * Height; ++Index)
		{
			const float Linear = UE::Color::DecodeSRGB(static_cast<float>((FirstCode + Index) / MaxCode));
			Pixels[Index] = FFloat16Color(FLinearColor(Linear, Linear, Linear, 1.0f));
			ExactLuma[Index] = EncodeSRGBDouble(Pixels[Index].GetFloats().R) * MaxCode;
		}

		FTmvMediaFrameMipImageBuffer Source(Image, 0);
		FTmvMediaFrameMipMemoryBuffer Destination;
		ASSERT_THAT(IsTrue(Destination.RequestAllocation(MakeYuvMipInfo(Width, Height, BitDepth))));
		ASSERT_THAT(IsTrue(UE::TmvMedia::FrameConverter::Convert(&Source, &Destination)));

		const uint16* Luma = static_cast<const uint16*>(Destination.GetPlaneBufferForComponent(0));
		const uint16* Cb = static_cast<const uint16*>(Destination.GetPlaneBufferForComponent(1));
		const uint16* Cr = static_cast<const uint16*>(Destination.GetPlaneBufferForComponent(2));
		ASSERT_THAT(IsTrue(Luma != nullptr && Cb != nullptr && Cr != nullptr));
		if (!Luma || !Cb || !Cr)
		{
			return;
		}

		for (int32 Index = 0; Index < Width * Height; ++Index)
		{
			ASSERT_THAT(IsTrue(FMath::Abs(Luma[Index] - ExactLuma[Index]) <= 0.51,
				*FString::Printf(TEXT("Pixel %d: luma code %d, exact value %.3f."), Index, Luma[Index], ExactLuma[Index])));
			ASSERT_THAT(AreEqual(ChromaMidScale, Cb[Index]));
			ASSERT_THAT(AreEqual(ChromaMidScale, Cr[Index]));
		}
	}

	/**
	 * An HDR source left linear has values above 1, which have no code in an integer plane: they must clamp to its
	 * largest code, not go past the plane's bit depth.
	 */
	TEST_METHOD(ValuesAboveFullScaleClampToTheLargestCode)
	{
		using namespace UE::TmvMedia::Tests;
		constexpr uint8 BitDepth = 12;
		constexpr uint16 MaxCode = (1 << BitDepth) - 1;
		constexpr uint16 ChromaMidScale = 1 << (BitDepth - 1);

		// Grey at 4, then pure red at 8: luma clamps for both; red's Cr clamps to the largest code and its Cb to 0.
		TSharedPtr<FImage> Image = MakeShared<FImage>(2, 1, 1, ERawImageFormat::RGBA16F, EGammaSpace::Linear);
		Image->AsRGBA16F()[0] = FFloat16Color(FLinearColor(4.0f, 4.0f, 4.0f, 1.0f));
		Image->AsRGBA16F()[1] = FFloat16Color(FLinearColor(8.0f, 0.0f, 0.0f, 1.0f));

		FTmvMediaFrameMipImageBuffer Source(Image, 0);
		FTmvMediaFrameMipMemoryBuffer Destination;
		ASSERT_THAT(IsTrue(Destination.RequestAllocation(MakeYuvMipInfo(2, 1, BitDepth, UE::Color::EEncoding::Linear))));
		ASSERT_THAT(IsTrue(UE::TmvMedia::FrameConverter::Convert(&Source, &Destination)));

		const uint16* Luma = static_cast<const uint16*>(Destination.GetPlaneBufferForComponent(0));
		const uint16* Cb = static_cast<const uint16*>(Destination.GetPlaneBufferForComponent(1));
		const uint16* Cr = static_cast<const uint16*>(Destination.GetPlaneBufferForComponent(2));
		ASSERT_THAT(IsTrue(Luma != nullptr && Cb != nullptr && Cr != nullptr));
		if (!Luma || !Cb || !Cr)
		{
			return;
		}

		ASSERT_THAT(AreEqual(MaxCode, Luma[0]));
		ASSERT_THAT(AreEqual(ChromaMidScale, Cb[0]));
		ASSERT_THAT(AreEqual(ChromaMidScale, Cr[0]));
		ASSERT_THAT(AreEqual(MaxCode, Luma[1]));
		ASSERT_THAT(AreEqual(uint16(0), Cb[1]));
		ASSERT_THAT(AreEqual(MaxCode, Cr[1]));
	}

	/**
	 * A subsampled chroma plane takes the top left pixel of each block, like the swizzle path: each of its codes must be
	 * the one a full resolution plane has at that pixel, and the luma plane must be the same as at full resolution.
	 */
	TEST_METHOD(SubsampledChromaTakesTheTopLeftPixelOfEachBlock)
	{
		using namespace UE::TmvMedia::Tests;
		constexpr int32 Width = 8;
		constexpr int32 Height = 4;
		constexpr int32 ChromaRatio = 2;
		constexpr uint8 BitDepth = 12;

		// Each conversion gets its own source, as it may work in place.
		FTmvMediaFrameMipImageBuffer FullSource(MakeGradientImage(Width, Height), 0);
		FTmvMediaFrameMipMemoryBuffer Full;
		ASSERT_THAT(IsTrue(Full.RequestAllocation(MakeYuvMipInfo(Width, Height, BitDepth))));
		ASSERT_THAT(IsTrue(UE::TmvMedia::FrameConverter::Convert(&FullSource, &Full)));

		FTmvMediaFrameMipImageBuffer SubsampledSource(MakeGradientImage(Width, Height), 0);
		FTmvMediaFrameMipMemoryBuffer Subsampled;
		ASSERT_THAT(IsTrue(Subsampled.RequestAllocation(MakeYuvMipInfo(Width, Height, BitDepth, UE::Color::EEncoding::sRGB, ChromaRatio))));
		ASSERT_THAT(IsTrue(UE::TmvMedia::FrameConverter::Convert(&SubsampledSource, &Subsampled)));

		for (int32 ComponentIndex = 0; ComponentIndex < 3; ++ComponentIndex)
		{
			const uint16* FullPlane = static_cast<const uint16*>(Full.GetPlaneBufferForComponent(ComponentIndex));
			const uint16* SubsampledPlane = static_cast<const uint16*>(Subsampled.GetPlaneBufferForComponent(ComponentIndex));
			ASSERT_THAT(IsTrue(FullPlane != nullptr && SubsampledPlane != nullptr));
			if (!FullPlane || !SubsampledPlane)
			{
				return;
			}

			const int32 Ratio = ComponentIndex == 0 ? 1 : ChromaRatio;
			for (int32 Y = 0; Y < Height / Ratio; ++Y)
			{
				for (int32 X = 0; X < Width / Ratio; ++X)
				{
					ASSERT_THAT(AreEqual(FullPlane[Y * Ratio * Width + X * Ratio], SubsampledPlane[Y * (Width / Ratio) + X],
						*FString::Printf(TEXT("Component %d at (%d, %d)."), ComponentIndex, X, Y)));
				}
			}
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
