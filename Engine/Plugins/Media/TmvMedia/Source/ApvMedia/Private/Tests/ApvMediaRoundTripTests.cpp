// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Apv/ApvDecoder.h"
#include "Apv/ApvEncoder.h"
#include "ApvMediaTmvEncoderOptions.h"
#include "Encoder/ITmvMediaEncoder.h"
#include "Transcoder/TmvMediaFrameMips.h"

namespace UE::ApvMedia::Tests
{
	constexpr int32 FrameWidth = 128;
	constexpr int32 FrameHeight = 64;
	constexpr int32 MaxSampleValue = 1023;

	static uint16* GetSampleRow(const oapv_imgb_t& InImage, int32 InPlane, int32 InRow)
	{
		return reinterpret_cast<uint16*>(static_cast<uint8*>(InImage.a[InPlane]) + InRow * InImage.s[InPlane]);
	}

	/** Smooth gradients, offset per plane, so every plane carries distinct content. */
	static void FillGradient(oapv_imgb_t& OutImage)
	{
		for (int32 Plane = 0; Plane < OutImage.np; ++Plane)
		{
			for (int32 Row = 0; Row < OutImage.h[Plane]; ++Row)
			{
				uint16* Samples = GetSampleRow(OutImage, Plane, Row);
				for (int32 Column = 0; Column < OutImage.w[Plane]; ++Column)
				{
					const int32 Horizontal = Column * MaxSampleValue / FMath::Max(1, OutImage.w[Plane] - 1);
					const int32 Vertical = Row * MaxSampleValue / FMath::Max(1, OutImage.h[Plane] - 1);
					Samples[Column] = static_cast<uint16>((Horizontal + Vertical + Plane * 256) / 2 % (MaxSampleValue + 1));
				}
			}
		}
	}

	static double ComputePlanePsnr(const oapv_imgb_t& InSource, const oapv_imgb_t& InDecoded, int32 InPlane)
	{
		double SquaredErrorSum = 0.0;
		for (int32 Row = 0; Row < InSource.h[InPlane]; ++Row)
		{
			const uint16* SourceSamples = GetSampleRow(InSource, InPlane, Row);
			const uint16* DecodedSamples = GetSampleRow(InDecoded, InPlane, Row);
			for (int32 Column = 0; Column < InSource.w[InPlane]; ++Column)
			{
				const double Difference = static_cast<double>(SourceSamples[Column]) - static_cast<double>(DecodedSamples[Column]);
				SquaredErrorSum += Difference * Difference;
			}
		}

		const double MeanSquaredError = SquaredErrorSum / (static_cast<double>(InSource.w[InPlane]) * InSource.h[InPlane]);
		if (MeanSquaredError <= 0.0)
		{
			return TNumericLimits<double>::Max();
		}
		return 10.0 * FMath::LogX(10.0, static_cast<double>(MaxSampleValue) * MaxSampleValue / MeanSquaredError);
	}
}

TEST_CLASS(FApvMediaRoundTripTests, "System.Plugins.TmvMedia.ApvMedia.RoundTrip")
{
	/**
	 * Encodes a frame with OpenAPV and decodes it again through ApvMedia's encoder and decoder contexts. Catches a
	 * prebuilt OpenAPV library that doesn't link, loads or produce correct output on a platform (wrong SIMD code for
	 * the CPU, ABI mismatch with the deployed header).
	 */
	TEST_METHOD(EncodeThenDecodeReproducesFrame)
	{
		using namespace UE::ApvMedia;
		using namespace UE::ApvMedia::Tests;

		FApvMediaTmvEncoderOptions EncoderOptions;
		EncoderOptions.NumThreads = 2;

		FTmvMediaEncoderMipInfo MipInfo;
		MipInfo.Width = FrameWidth;
		MipInfo.Height = FrameHeight;

		FApvEncoderContext Encoder(EncoderOptions, MipInfo, FTmvMediaFrameTimeInfo(), nullptr);
		ASSERT_THAT(IsTrue(Encoder.IsValid()));

		// FApvFrames releases the image buffers it holds.
		FApvFrames SourceFrames;
		SourceFrames.num_frms = 1;
		SourceFrames.frm[0].imgb = FApvImageBitmap::Create(FrameWidth, FrameHeight, OAPV_CS_YCBCR422_10LE);
		ASSERT_THAT(IsNotNull(SourceFrames.frm[0].imgb));
		SourceFrames.frm[0].group_id = 1;
		SourceFrames.frm[0].pbu_type = OAPV_PBU_TYPE_PRIMARY_FRAME;
		FillGradient(*SourceFrames.frm[0].imgb);

		TArray64<uint8> BitStreamBuffer;
		BitStreamBuffer.SetNumUninitialized(FrameWidth * FrameHeight * 8);

		oapv_bitb_t BitStream;
		FMemory::Memzero(&BitStream, sizeof(BitStream));
		BitStream.addr = BitStreamBuffer.GetData();
		BitStream.bsize = static_cast<int>(BitStreamBuffer.Num());

		oapve_stat_t EncodeStat;
		FMemory::Memzero(&EncodeStat, sizeof(EncodeStat));
		FApvFrames ReconstructedFrames;
		const int EncodeResult = oapve_encode(Encoder.eid, &SourceFrames, Encoder.mid, &BitStream, &EncodeStat, &ReconstructedFrames);
		ASSERT_THAT(IsTrue(OAPV_SUCCEEDED(EncodeResult), GetApvErrorString(EncodeResult)));
		ASSERT_THAT(IsTrue(EncodeStat.write > 0 && EncodeStat.write <= BitStream.bsize));

		FApvDecoderContext Decoder(2);
		ASSERT_THAT(IsTrue(Decoder.IsValid()));

		FApvFrames DecodedFrames;
		DecodedFrames.num_frms = 1;
		DecodedFrames.frm[0].imgb = FApvImageBitmap::Create(FrameWidth, FrameHeight, OAPV_CS_YCBCR422_10LE);
		ASSERT_THAT(IsNotNull(DecodedFrames.frm[0].imgb));

		// The encoder writes a big-endian access unit size ahead of the access unit; the decoder takes the access unit only.
		constexpr int32 AccessUnitSizeBytes = 4;
		const uint8* AccessUnitSize = BitStreamBuffer.GetData();
		const uint32 StoredAccessUnitSize = (uint32(AccessUnitSize[0]) << 24) | (uint32(AccessUnitSize[1]) << 16) | (uint32(AccessUnitSize[2]) << 8) | uint32(AccessUnitSize[3]);
		ASSERT_THAT(AreEqual(static_cast<uint32>(EncodeStat.write - AccessUnitSizeBytes), StoredAccessUnitSize));

		oapv_bitb_t AccessUnit;
		FMemory::Memzero(&AccessUnit, sizeof(AccessUnit));
		AccessUnit.addr = BitStreamBuffer.GetData() + AccessUnitSizeBytes;
		AccessUnit.ssize = EncodeStat.write - AccessUnitSizeBytes;

		oapvd_stat_t DecodeStat;
		FMemory::Memzero(&DecodeStat, sizeof(DecodeStat));
		const int DecodeResult = oapvd_decode(Decoder.did, &AccessUnit, &DecodedFrames, nullptr, &DecodeStat);
		ASSERT_THAT(IsTrue(OAPV_SUCCEEDED(DecodeResult), GetApvErrorString(DecodeResult)));

		const oapv_imgb_t& Source = *SourceFrames.frm[0].imgb;
		const oapv_imgb_t& Decoded = *DecodedFrames.frm[0].imgb;
		ASSERT_THAT(AreEqual(Source.np, Decoded.np));

		// Lossy, but at this size the default band's bit budget leaves the gradients nearly untouched.
		constexpr double MinPsnr = 40.0;
		for (int32 Plane = 0; Plane < Source.np; ++Plane)
		{
			const double Psnr = ComputePlanePsnr(Source, Decoded, Plane);
			ASSERT_THAT(IsTrue(Psnr >= MinPsnr, *FString::Printf(TEXT("Plane %d PSNR %.2f dB is below %.1f dB"), Plane, Psnr, MinPsnr)));
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
