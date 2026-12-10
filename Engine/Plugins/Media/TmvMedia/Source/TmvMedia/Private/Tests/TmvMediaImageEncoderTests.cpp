// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "ColorManagement/TransferFunctions.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "Encoder/TmvMediaImageEncoder.h"
#include "IImageWrapperModule.h"
#include "ITmvMediaModule.h"
#include "ImageCore.h"
#include "Math/Float16.h"
#include "Modules/ModuleManager.h"
#include "SampleConverter/TmvMediaFrameMipMemoryBuffer.h"
#include "Serialization/MemoryWriter.h"
#include "StructUtils/InstancedStruct.h"
#include "Transcoder/TmvMediaFrameMips.h"

namespace UE::TmvMedia::Tests
{
	/** Access unit writing to memory, as the encoder stage gives encoders. */
	class FTestAccessUnit : public ITmvMediaEncoderAccessUnit
	{
	public:
		TArray64<uint8> Bytes;
		mutable FMemoryWriter64 Writer{ Bytes, true };
		FString Filename = TEXT("Frame0.png");

		virtual int64 Tell() const override { return Writer.Tell(); }
		virtual int64 GetTotalSize() const override { return Writer.TotalSize(); }
		virtual bool Seek(int64 InOffset) override { Writer.Seek(InOffset); return true; }
		virtual int64 Write(const void* InBuffer, int64 InSize) override { Writer.Serialize(const_cast<void*>(InBuffer), InSize); return InSize; }
		virtual int32 GetFrameId() const override { return 0; }
		virtual const FString& GetFilename() const override { return Filename; }
		virtual FArchive* GetUnderlyingArchive() const override { return &Writer; }
	};

	/** Encodes one frame of the given linear colours (row-major) and returns the access unit's bytes. */
	static TArray64<uint8> EncodeFrame(ITmvMediaEncoder& InEncoder, int32 InWidth, int32 InHeight, TConstArrayView<FLinearColor> InPixels)
	{
		FTmvMediaEncoderMipInfo FrameInfo;
		FrameInfo.Width = InWidth;
		FrameInfo.Height = InHeight;
		TArray<FTmvMediaFrameMipInfo> MipInfos;
		if (InEncoder.RequestMipInfos(FTmvMediaFrameTimeInfo(), FrameInfo, MipInfos, nullptr) != ETmvMediaEncoderResult::Success || MipInfos.IsEmpty())
		{
			return {};
		}

		TSharedPtr<FTmvMediaFrameMipMemoryBuffer> Buffer = MakeShared<FTmvMediaFrameMipMemoryBuffer>();
		if (!Buffer->RequestAllocation(MipInfos[0]))
		{
			return {};
		}
		FFloat16Color* Pixels = static_cast<FFloat16Color*>(Buffer->GetPlaneBufferForComponent(0));
		for (int32 Index = 0; Index < InPixels.Num(); ++Index)
		{
			Pixels[Index] = FFloat16Color(InPixels[Index]);
		}

		FTestAccessUnit AccessUnit;
		FTmvMediaEncoderMipRequest Request;
		Request.MipBuffer = Buffer;
		TArray<FTmvMediaEncoderMipRequest> Requests = { Request };
		if (InEncoder.Encode(FTmvMediaFrameTimeInfo(), FTmvMediaFrameSourceInfo(), AccessUnit, Requests, nullptr) != ETmvMediaEncoderResult::Success)
		{
			return {};
		}
		return MoveTemp(AccessUnit.Bytes);
	}
}

TEST_CLASS(FTmvMediaImageEncoderTests, "System.Plugins.TmvMedia.ImageEncoder")
{
	/** An 8-bit sRGB frame read as linear half float, the way both frame paths deliver it, comes out unchanged. */
	TEST_METHOD(SrgbConversionRoundTripsEvery8BitValue)
	{
		TArray<uint16> Half;
		for (int32 Code = 0; Code < 256; ++Code)
		{
			const float Linear = UE::Color::Decode(UE::Color::EEncoding::sRGB, Code / 255.0f);
			const FFloat16 Channel(Linear);
			const FFloat16 Alpha(Code / 255.0f);
			Half.Append({ Channel.Encoded, Channel.Encoded, Channel.Encoded, Alpha.Encoded });
		}
		TArray<uint8> Bgra;
		Bgra.SetNumZeroed(256 * 4);
		UE::TmvMedia::ConvertLinearHalfToSrgbBgra8(Half.GetData(), 256, 1, 256 * 4 * sizeof(uint16), Bgra.GetData());
		for (int32 Code = 0; Code < 256; ++Code)
		{
			ASSERT_THAT(AreEqual(Code, static_cast<int32>(Bgra[Code * 4])));
			ASSERT_THAT(AreEqual(Code, static_cast<int32>(Bgra[Code * 4 + 3])));
		}
	}

	TEST_METHOD(Bgra8EncoderWritesBlueGreenRedAlphaRowsTopDown)
	{
		using namespace UE::TmvMedia;
		FTmvMediaBgra8Encoder Encoder;
		const TArray<FLinearColor> Pixels = { FLinearColor::Red, FLinearColor::Green, FLinearColor::Blue, FLinearColor(1.0f, 1.0f, 1.0f, 0.0f) };
		const TArray64<uint8> Bytes = Tests::EncodeFrame(Encoder, 2, 2, Pixels);
		const TArray64<uint8> Expected = { 0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255, 255, 255, 255, 0 };
		ASSERT_THAT(IsTrue(Bytes == Expected));
	}

	TEST_METHOD(PngEncoderWritesADecodableImage)
	{
		using namespace UE::TmvMedia;
		FTmvMediaImageEncoderOptions Options;
		FTmvMediaImageEncoder Encoder(Options);
		const TArray<FLinearColor> Pixels = { FLinearColor::Red, FLinearColor(0.0f, 0.0f, 1.0f, 0.5f) };
		const TArray64<uint8> Png = Tests::EncodeFrame(Encoder, 2, 1, Pixels);
		ASSERT_THAT(IsFalse(Png.IsEmpty()));

		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		FImage Decoded;
		ASSERT_THAT(IsTrue(ImageWrapperModule.DecompressImage(Png.GetData(), Png.Num(), Decoded)));
		ASSERT_THAT(AreEqual(2, Decoded.SizeX));
		Decoded.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		const FColor* Colors = Decoded.AsBGRA8().GetData();
		ASSERT_THAT(AreEqual(FColor(255, 0, 0, 255), Colors[0]));
		ASSERT_THAT(AreEqual(FColor(0, 0, 255, 128), Colors[1]));

		// Without alpha the pixel is kept and its alpha dropped.
		Options.bWriteAlpha = false;
		FTmvMediaImageEncoder OpaqueEncoder(Options);
		const TArray64<uint8> OpaquePng = Tests::EncodeFrame(OpaqueEncoder, 2, 1, Pixels);
		FImage OpaqueDecoded;
		ASSERT_THAT(IsTrue(ImageWrapperModule.DecompressImage(OpaquePng.GetData(), OpaquePng.Num(), OpaqueDecoded)));
		OpaqueDecoded.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		ASSERT_THAT(AreEqual(FColor(0, 0, 255, 255), OpaqueDecoded.AsBGRA8()[1]));
	}

	TEST_METHOD(JpegEncoderUsesItsExtensionAndDecodes)
	{
		using namespace UE::TmvMedia;
		FTmvMediaImageEncoderOptions Options;
		Options.Format = ETmvMediaImageEncoderFormat::Jpeg;
		ASSERT_THAT(AreEqual(FString(TEXT("jpg")), Options.GetFileSequenceExtension()));
		FTmvMediaImageEncoder Encoder(Options);
		TArray<FLinearColor> Pixels;
		Pixels.Init(FLinearColor(0.2f, 0.4f, 0.6f, 1.0f), 16 * 16);
		const TArray64<uint8> Jpeg = Tests::EncodeFrame(Encoder, 16, 16, Pixels);
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		ASSERT_THAT(AreEqual(EImageFormat::JPEG, ImageWrapperModule.DetectImageFormat(Jpeg.GetData(), Jpeg.Num())));
	}

	TEST_METHOD(EncodersAreRegisteredByName)
	{
		ITmvMediaModule& Module = ITmvMediaModule::GetOrLoad();
		for (const TCHAR* Name : { TEXT("Image"), TEXT("Bgra8") })
		{
			const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Factory = Module.FindEncoderFactory(FName(Name));
			ASSERT_THAT(IsTrue(Factory.IsValid()));
			TInstancedStruct<FTmvMediaEncoderOptions> Options;
			Factory->GetEncoderOptions(Options);
			ASSERT_THAT(AreEqual(FName(Name), Options.Get().GetEncoderName()));
			ASSERT_THAT(IsTrue(Factory->CreateEncoder(FString(), Options).IsValid()));
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
