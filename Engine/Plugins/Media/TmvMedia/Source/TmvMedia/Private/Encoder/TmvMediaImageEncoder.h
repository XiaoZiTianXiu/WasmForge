// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Encoder/ITmvMediaEncoder.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "Encoder/TmvMediaImageEncoderOptions.h"
#include "UObject/NameTypes.h"

namespace UE::TmvMedia
{
	/**
	 * Converts a linear half-float RGBA frame to 8-bit sRGB in B, G, R, A byte order. Exact for every half value, so an
	 * 8-bit sRGB source read in linear half float comes out as it went in.
	 */
	void ConvertLinearHalfToSrgbBgra8(const void* InHalfRgba, int32 InWidth, int32 InHeight, int64 InSourceStride, uint8* OutBgra);

	/** Encoders taking frames as linear half-float RGBA, one mip, converted to 8-bit sRGB themselves. */
	class FTmvMediaSrgb8EncoderBase : public ITmvMediaEncoder
	{
	public:
		//~ Begin ITmvMediaEncoder
		virtual ETmvMediaEncoderResult RequestMipInfos(
			const FTmvMediaFrameTimeInfo& InTimeInfo,
			const FTmvMediaEncoderMipInfo& InFrameInfo,
			TArray<FTmvMediaFrameMipInfo>& OutFrameMipInfo,
			FTmvMediaMessageContext* OutMessageContext) override;

		virtual ETmvMediaEncoderResult Encode(
			const FTmvMediaFrameTimeInfo& InTimeInfo,
			const FTmvMediaFrameSourceInfo& InSourceInfo,
			ITmvMediaEncoderAccessUnit& InAccessUnit,
			TArrayView<FTmvMediaEncoderMipRequest> InMipRequests,
			FTmvMediaMessageContext* OutMessageContext) override;
		//~ End ITmvMediaEncoder

	protected:
		/** Writes the converted frame to the access unit. */
		virtual bool WriteFrame(const TArray64<uint8>& InBgra, int32 InWidth, int32 InHeight, ITmvMediaEncoderAccessUnit& InAccessUnit, FTmvMediaMessageContext* OutMessageContext) = 0;
	};

	class FTmvMediaImageEncoder : public FTmvMediaSrgb8EncoderBase
	{
	public:
		explicit FTmvMediaImageEncoder(const FTmvMediaImageEncoderOptions& InOptions);

	protected:
		virtual bool WriteFrame(const TArray64<uint8>& InBgra, int32 InWidth, int32 InHeight, ITmvMediaEncoderAccessUnit& InAccessUnit, FTmvMediaMessageContext* OutMessageContext) override;

	private:
		FTmvMediaImageEncoderOptions Options;
	};

	class FTmvMediaBgra8Encoder : public FTmvMediaSrgb8EncoderBase
	{
	protected:
		virtual bool WriteFrame(const TArray64<uint8>& InBgra, int32 InWidth, int32 InHeight, ITmvMediaEncoderAccessUnit& InAccessUnit, FTmvMediaMessageContext* OutMessageContext) override;
	};

	class FTmvMediaImageEncoderFactory : public ITmvMediaEncoderFactory
	{
	public:
		static const FLazyName EncoderName;

		//~ Begin ITmvMediaEncoderFactory
		virtual FName GetName() const override;
		virtual FText GetDisplayName() const override;
		virtual bool SupportsMemoryAccessUnit() const override { return true; }
		virtual void GetEncoderOptions(TInstancedStruct<FTmvMediaEncoderOptions>& OutOptions) const override;
		virtual TSharedPtr<ITmvMediaEncoder, ESPMode::ThreadSafe> CreateEncoder(const FString& InCodecFormat, const TInstancedStruct<FTmvMediaEncoderOptions>& InOptions) override;
		//~ End ITmvMediaEncoderFactory
	};

	class FTmvMediaBgra8EncoderFactory : public ITmvMediaEncoderFactory
	{
	public:
		static const FLazyName EncoderName;

		//~ Begin ITmvMediaEncoderFactory
		virtual FName GetName() const override;
		virtual FText GetDisplayName() const override;
		virtual bool SupportsMemoryAccessUnit() const override { return true; }
		virtual void GetEncoderOptions(TInstancedStruct<FTmvMediaEncoderOptions>& OutOptions) const override;
		virtual TSharedPtr<ITmvMediaEncoder, ESPMode::ThreadSafe> CreateEncoder(const FString& InCodecFormat, const TInstancedStruct<FTmvMediaEncoderOptions>& InOptions) override;
		//~ End ITmvMediaEncoderFactory
	};
}
