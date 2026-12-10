// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Encoder/TmvMediaImageEncoder.h"

#include "ColorManagement/TransferFunctions.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Math/Float16.h"
#include "Modules/ModuleManager.h"
#include "SampleConverter/TmvMediaFrameMipBuffer.h"
#include "StructUtils/InstancedStruct.h"
#include "TmvMediaLog.h"
#include "Utils/TmvMediaMessageContext.h"
#include "Utils/TmvMediaUtils.h"

#define LOCTEXT_NAMESPACE "TmvMediaImageEncoder"

namespace UE::TmvMedia
{
	namespace ImageEncoder
	{
		/** 8-bit sRGB value of every half-float bit pattern, clamped to [0, 1]. */
		const TArray<uint8>& GetHalfToSrgb8Table()
		{
			static const TArray<uint8> Table = []()
			{
				TArray<uint8> Values;
				Values.SetNumUninitialized(65536);
				for (int32 Bits = 0; Bits < 65536; ++Bits)
				{
					FFloat16 Half;
					Half.Encoded = static_cast<uint16>(Bits);
					const float Linear = Half.GetFloat();
					const float Clamped = FMath::IsFinite(Linear) ? FMath::Clamp(Linear, 0.0f, 1.0f) : 0.0f;
					const float Encoded = UE::Color::Encode(UE::Color::EEncoding::sRGB, Clamped);
					Values[Bits] = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(Encoded * 255.0f), 0, 255));
				}
				return Values;
			}();
			return Table;
		}

		/** 8-bit alpha of every half-float bit pattern: alpha is linear. */
		const TArray<uint8>& GetHalfToUnorm8Table()
		{
			static const TArray<uint8> Table = []()
			{
				TArray<uint8> Values;
				Values.SetNumUninitialized(65536);
				for (int32 Bits = 0; Bits < 65536; ++Bits)
				{
					FFloat16 Half;
					Half.Encoded = static_cast<uint16>(Bits);
					const float Value = Half.GetFloat();
					Values[Bits] = static_cast<uint8>(FMath::IsFinite(Value) ? FMath::Clamp(FMath::RoundToInt32(Value * 255.0f), 0, 255) : 0);
				}
				return Values;
			}();
			return Table;
		}
	}

	void ConvertLinearHalfToSrgbBgra8(const void* InHalfRgba, int32 InWidth, int32 InHeight, int64 InSourceStride, uint8* OutBgra)
	{
		const uint8* ColorTable = ImageEncoder::GetHalfToSrgb8Table().GetData();
		const uint8* AlphaTable = ImageEncoder::GetHalfToUnorm8Table().GetData();
		for (int32 Y = 0; Y < InHeight; ++Y)
		{
			const uint16* Source = reinterpret_cast<const uint16*>(static_cast<const uint8*>(InHalfRgba) + Y * InSourceStride);
			uint8* Dest = OutBgra + static_cast<int64>(Y) * InWidth * 4;
			for (int32 X = 0; X < InWidth; ++X)
			{
				Dest[0] = ColorTable[Source[2]];
				Dest[1] = ColorTable[Source[1]];
				Dest[2] = ColorTable[Source[0]];
				Dest[3] = AlphaTable[Source[3]];
				Source += 4;
				Dest += 4;
			}
		}
	}

	ETmvMediaEncoderResult FTmvMediaSrgb8EncoderBase::RequestMipInfos(
		const FTmvMediaFrameTimeInfo& InTimeInfo,
		const FTmvMediaEncoderMipInfo& InFrameInfo,
		TArray<FTmvMediaFrameMipInfo>& OutFrameMipInfo,
		FTmvMediaMessageContext* OutMessageContext)
	{
		if (InFrameInfo.Width <= 0 || InFrameInfo.Height <= 0)
		{
			FText Message = FText::Format(LOCTEXT("InvalidDimensions", "Frame has invalid dimensions ({0} x {1})"),
				FText::AsNumber(InFrameInfo.Width), FText::AsNumber(InFrameInfo.Height));
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogTmvMedia, Error, TEXT("RequestMipInfos"), Message);
			return ETmvMediaEncoderResult::Fail;
		}

		// Linear half float, so the GPU and CPU frame paths deliver the same thing and the sRGB encode happens here.
		FTmvMediaFrameMipInfo MipInfo;
		MipInfo.MipLevel = 0;
		MipInfo.Width = MipInfo.TileWidth = InFrameInfo.Width;
		MipInfo.Height = MipInfo.TileHeight = InFrameInfo.Height;
		MipInfo.NumTiles = FIntPoint(1, 1);
		MipInfo.NumComponents = 4;
		MipInfo.ColorModel = ETmvMediaFrameColorModel::RGB;
		MipInfo.ColorInfo.Encoding = UE::Color::EEncoding::Linear;
		MipInfo.ColorInfo.ColorSpace = UE::Color::EColorSpace::sRGB;
		MipInfo.ColorInfo.YuvMatrix = ETmvMediaFrameColorMatrix::Identity;
		MipInfo.ColorInfo.YuvMatrixRange = ETmvMediaFrameColorMatrixRange::Full;
		MipInfo.Layout = ETmvMediaFrameBufferLayout::ScanLine;

		FTmvMediaFramePlaneInfo& Plane = MipInfo.Planes.AddDefaulted_GetRef();
		Plane.NumComponents = 4;
		Plane.BitDepth = 16;
		Plane.Type = ETmvMediaFrameComponentType::Float;
		Plane.Width = InFrameInfo.Width;
		Plane.Height = InFrameInfo.Height;
		Plane.Stride = InFrameInfo.Width * 4 * sizeof(uint16);
		Plane.NumLines = InFrameInfo.Height;
		Plane.ComponentLayout = ETmvMediaFrameComponentLayout::Packed;

		OutFrameMipInfo.Reset();
		OutFrameMipInfo.Add(MoveTemp(MipInfo));
		return ETmvMediaEncoderResult::Success;
	}

	ETmvMediaEncoderResult FTmvMediaSrgb8EncoderBase::Encode(
		const FTmvMediaFrameTimeInfo& InTimeInfo,
		const FTmvMediaFrameSourceInfo& InSourceInfo,
		ITmvMediaEncoderAccessUnit& InAccessUnit,
		TArrayView<FTmvMediaEncoderMipRequest> InMipRequests,
		FTmvMediaMessageContext* OutMessageContext)
	{
		if (InMipRequests.IsEmpty() || !InMipRequests[0].MipBuffer)
		{
			FText Message = LOCTEXT("NoFrame", "No frame to encode");
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogTmvMedia, Error, TEXT("Encode"), Message);
			return ETmvMediaEncoderResult::Fail;
		}

		FTmvMediaEncoderMipRequest& Request = InMipRequests[0];
		const FTmvMediaFrameMipInfo& MipInfo = Request.MipBuffer->GetMipInfoRef();
		const bool bIsExpectedLayout = MipInfo.Planes.Num() == 1
			&& MipInfo.Planes[0].NumComponents == 4
			&& MipInfo.Planes[0].BitDepth == 16
			&& MipInfo.Planes[0].Type == ETmvMediaFrameComponentType::Float;
		if (!bIsExpectedLayout)
		{
			FText Message = LOCTEXT("UnexpectedLayout", "Frame is not in the requested half-float RGBA layout");
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogTmvMedia, Error, TEXT("Encode"), Message);
			return ETmvMediaEncoderResult::Fail;
		}

		TArray64<uint8> Bgra;
		Bgra.SetNumUninitialized(static_cast<int64>(MipInfo.Width) * MipInfo.Height * 4);
		ConvertLinearHalfToSrgbBgra8(Request.MipBuffer->GetPlaneBufferForComponent(0), MipInfo.Width, MipInfo.Height, MipInfo.Planes[0].Stride, Bgra.GetData());

		if (!WriteFrame(Bgra, MipInfo.Width, MipInfo.Height, InAccessUnit, OutMessageContext))
		{
			return ETmvMediaEncoderResult::Fail;
		}

		for (FTmvMediaEncoderMipRequest& MipRequest : InMipRequests)
		{
			MipRequest.OutResult = ETmvMediaEncoderResult::Success;
		}
		return ETmvMediaEncoderResult::Success;
	}

	FTmvMediaImageEncoder::FTmvMediaImageEncoder(const FTmvMediaImageEncoderOptions& InOptions)
		: Options(InOptions)
	{
	}

	bool FTmvMediaImageEncoder::WriteFrame(const TArray64<uint8>& InBgra, int32 InWidth, int32 InHeight, ITmvMediaEncoderAccessUnit& InAccessUnit, FTmvMediaMessageContext* OutMessageContext)
	{
		EImageFormat ImageFormat = EImageFormat::PNG;
		int32 Quality = 0;
		bool bFormatHoldsAlpha = true;
		switch (Options.Format)
		{
		case ETmvMediaImageEncoderFormat::Png:
			ImageFormat = EImageFormat::PNG;
			break;
		case ETmvMediaImageEncoderFormat::Jpeg:
			ImageFormat = EImageFormat::JPEG;
			Quality = Options.JpegQuality;
			bFormatHoldsAlpha = false;
			break;
		case ETmvMediaImageEncoderFormat::Bmp:
			ImageFormat = EImageFormat::BMP;
			bFormatHoldsAlpha = false;
			break;
		case ETmvMediaImageEncoderFormat::Tga:
			ImageFormat = EImageFormat::TGA;
			break;
		}

		FImageView Image(const_cast<uint8*>(InBgra.GetData()), InWidth, InHeight, 1, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		TArray64<uint8> Opaque;
		if (!Options.bWriteAlpha || !bFormatHoldsAlpha)
		{
			// An opaque image writes without an alpha channel.
			Opaque = InBgra;
			for (int64 Index = 3; Index < Opaque.Num(); Index += 4)
			{
				Opaque[Index] = 255;
			}
			Image.RawData = Opaque.GetData();
		}

		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TArray64<uint8> Compressed;
		if (!ImageWrapperModule.CompressImage(Compressed, ImageFormat, Image, Quality) || Compressed.IsEmpty())
		{
			FText Message = FText::Format(LOCTEXT("CompressFailed", "Failed to compress the frame as {0}"), FText::FromString(Options.GetFileSequenceExtension()));
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogTmvMedia, Error, TEXT("Encode"), Message);
			return false;
		}
		return InAccessUnit.Write(Compressed.GetData(), Compressed.Num()) == Compressed.Num();
	}

	bool FTmvMediaBgra8Encoder::WriteFrame(const TArray64<uint8>& InBgra, int32 InWidth, int32 InHeight, ITmvMediaEncoderAccessUnit& InAccessUnit, FTmvMediaMessageContext* OutMessageContext)
	{
		return InAccessUnit.Write(InBgra.GetData(), InBgra.Num()) == InBgra.Num();
	}

	const FLazyName FTmvMediaImageEncoderFactory::EncoderName(TEXT("Image"));

	FName FTmvMediaImageEncoderFactory::GetName() const
	{
		return EncoderName;
	}

	FText FTmvMediaImageEncoderFactory::GetDisplayName() const
	{
		return LOCTEXT("ImageFactoryDisplayName", "Image (PNG, JPEG, BMP, TGA)");
	}

	void FTmvMediaImageEncoderFactory::GetEncoderOptions(TInstancedStruct<FTmvMediaEncoderOptions>& OutOptions) const
	{
		OutOptions.InitializeAs<FTmvMediaImageEncoderOptions>();
	}

	TSharedPtr<ITmvMediaEncoder, ESPMode::ThreadSafe> FTmvMediaImageEncoderFactory::CreateEncoder(const FString& InCodecFormat, const TInstancedStruct<FTmvMediaEncoderOptions>& InOptions)
	{
		if (const FTmvMediaImageEncoderOptions* Options = InOptions.GetPtr<FTmvMediaImageEncoderOptions>())
		{
			return MakeShared<FTmvMediaImageEncoder, ESPMode::ThreadSafe>(*Options);
		}
		UE_LOGF(LogTmvMedia, Error, "Image encoder: unexpected encoder options (%ls).",
			InOptions.GetScriptStruct() ? *InOptions.GetScriptStruct()->GetName() : TEXT("<null>"));
		return nullptr;
	}

	const FLazyName FTmvMediaBgra8EncoderFactory::EncoderName(TEXT("Bgra8"));

	FName FTmvMediaBgra8EncoderFactory::GetName() const
	{
		return EncoderName;
	}

	FText FTmvMediaBgra8EncoderFactory::GetDisplayName() const
	{
		return LOCTEXT("Bgra8FactoryDisplayName", "BGRA8 (uncompressed, for encoding muxers)");
	}

	void FTmvMediaBgra8EncoderFactory::GetEncoderOptions(TInstancedStruct<FTmvMediaEncoderOptions>& OutOptions) const
	{
		OutOptions.InitializeAs<FTmvMediaBgra8EncoderOptions>();
	}

	TSharedPtr<ITmvMediaEncoder, ESPMode::ThreadSafe> FTmvMediaBgra8EncoderFactory::CreateEncoder(const FString& InCodecFormat, const TInstancedStruct<FTmvMediaEncoderOptions>& InOptions)
	{
		return MakeShared<FTmvMediaBgra8Encoder, ESPMode::ThreadSafe>();
	}
}

FName FTmvMediaImageEncoderOptions::GetEncoderName() const
{
	return UE::TmvMedia::FTmvMediaImageEncoderFactory::EncoderName;
}

FString FTmvMediaImageEncoderOptions::GetFileSequenceExtension() const
{
	switch (Format)
	{
	case ETmvMediaImageEncoderFormat::Jpeg:
		return TEXT("jpg");
	case ETmvMediaImageEncoderFormat::Bmp:
		return TEXT("bmp");
	case ETmvMediaImageEncoderFormat::Tga:
		return TEXT("tga");
	case ETmvMediaImageEncoderFormat::Png:
	default:
		return TEXT("png");
	}
}

FName FTmvMediaBgra8EncoderOptions::GetEncoderName() const
{
	return UE::TmvMedia::FTmvMediaBgra8EncoderFactory::EncoderName;
}

uint32 FTmvMediaBgra8EncoderOptions::GetCodecFourCC() const
{
	return UE::TmvMedia::Utils::MakeFourCC('B', 'G', 'R', 'A');
}

#undef LOCTEXT_NAMESPACE
