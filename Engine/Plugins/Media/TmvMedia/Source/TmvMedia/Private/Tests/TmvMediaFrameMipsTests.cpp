// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "ImageCore.h"
#include "Math/Float16Color.h"
#include "SampleConverter/TmvMediaFrameMipBuffer.h"
#include "Transcoder/TmvMediaFrameMips.h"

namespace UE::TmvMedia::Tests
{
	static TSharedPtr<FImage> MakeHalfImage(int32 InWidth, int32 InHeight)
	{
		TSharedPtr<FImage> Image = MakeShared<FImage>(InWidth, InHeight, 1, ERawImageFormat::RGBA16F, EGammaSpace::Linear);
		FMemory::Memzero(Image->RawData.GetData(), Image->RawData.Num());
		return Image;
	}

	static const FFloat16Color* GetPixels(const FTmvMediaFrameMipBufferHandle& InMip)
	{
		return InMip ? static_cast<const FFloat16Color*>(InMip->GetPlaneBufferForComponent(0)) : nullptr;
	}
}

TEST_CLASS(FTmvMediaFrameMipsTests, "System.Plugins.TmvMedia.FrameMips")
{
	/**
	 * Transcoded sources are often linear HDR (EXR), with highlights far above 1. Their mips must stay non-negative
	 * and keep the image's energy: a downsampling filter with negative lobes (the cubic filters) writes negative
	 * values next to bright pixels. The bright pixel stands for an HDR highlight.
	 */
	TEST_METHOD(BrightPixelSpreadsWithoutNegativeValues)
	{
		using namespace UE::TmvMedia::Tests;
		constexpr int32 Size = 16;
		constexpr float Bright = 60000.0f;
		TSharedPtr<FImage> Mip0 = MakeHalfImage(Size, Size);
		Mip0->AsRGBA16F()[5 * Size + 6] = FFloat16Color(FLinearColor(Bright, Bright, Bright, 1.0f));

		FTmvMediaFrameMips Mips;
		ASSERT_THAT(IsTrue(Mips.Init(Mip0, /*bInGenerateMips*/ true)));
		ASSERT_THAT(AreEqual(5, Mips.MipBuffers.Num()));

		for (int32 MipLevel = 1; MipLevel < Mips.MipBuffers.Num(); ++MipLevel)
		{
			const FFloat16Color* MipPixels = GetPixels(Mips.MipBuffers[MipLevel]);
			ASSERT_THAT(IsNotNull(MipPixels));
			if (!MipPixels)
			{
				return;
			}
			const int32 NumPixels = (Size >> MipLevel) * (Size >> MipLevel);
			for (int32 Index = 0; Index < NumPixels; ++Index)
			{
				const FLinearColor Value = MipPixels[Index].GetFloats();
				ASSERT_THAT(IsTrue(FMath::IsFinite(Value.R) && Value.R >= 0.0f));
			}
		}

		// The energy of the bright pixel ends up, undiminished, in the 1x1 mip.
		const FFloat16Color* LastMip = GetPixels(Mips.MipBuffers.Last());
		ASSERT_THAT(IsNotNull(LastMip));
		if (LastMip)
		{
			ASSERT_THAT(IsNear(Bright / (Size * Size), LastMip->R.GetFloat(), 0.01f));
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
