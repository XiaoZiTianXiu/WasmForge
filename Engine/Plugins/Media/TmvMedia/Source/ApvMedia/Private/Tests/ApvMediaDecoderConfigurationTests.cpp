// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Apv/ApvDecoderConfiguration.h"
#include "Apv/ApvEncoder.h"
#include "Apv/ApvParser.h"
#include "ApvMediaTmvEncoderOptions.h"
#include "Encoder/ITmvMediaEncoder.h"
#include "Encoder/TmvMediaCodecConfiguration.h"
#include "Memory/MemoryView.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Transcoder/TmvMediaFrameMips.h"

namespace UE::ApvMedia::Tests
{
	constexpr int32 SampleEntryFrameWidth = 128;
	constexpr int32 SampleEntryFrameHeight = 64;

	/** Encodes one access unit the way the TMV encoder does: a primary frame, then the mips as non-primary frames. */
	static bool EncodeAccessUnit(bool bInEnableMips, TArray64<uint8>& OutAccessUnit, int32& OutNumFrames)
	{
		FApvMediaTmvEncoderOptions EncoderOptions;
		EncoderOptions.NumThreads = 2;

		FTmvMediaEncoderMipInfo MipInfo;
		MipInfo.Width = SampleEntryFrameWidth;
		MipInfo.Height = SampleEntryFrameHeight;
		MipInfo.bEnableMips = bInEnableMips;
		MipInfo.ColorInfo.YuvMatrix = ETmvMediaFrameColorMatrix::Rec709;

		FApvEncoderContext Encoder(EncoderOptions, MipInfo, FTmvMediaFrameTimeInfo(), nullptr);
		if (!Encoder.IsValid())
		{
			return false;
		}

		// Same mip chain as the encoder context: halve until a 4:2:2 width would be odd.
		OutNumFrames = 1;
		while (bInEnableMips && OutNumFrames < OAPV_MAX_NUM_FRAMES && ((SampleEntryFrameWidth >> OutNumFrames) % 2) == 0)
		{
			++OutNumFrames;
		}

		// FApvFrames releases the image buffers it holds.
		FApvFrames SourceFrames;
		SourceFrames.num_frms = OutNumFrames;
		for (int32 FrameIndex = 0; FrameIndex < OutNumFrames; ++FrameIndex)
		{
			const int32 Width = SampleEntryFrameWidth >> FrameIndex;
			const int32 Height = FMath::Max(1, SampleEntryFrameHeight >> FrameIndex);
			SourceFrames.frm[FrameIndex].imgb = FApvImageBitmap::Create(Width, Height, OAPV_CS_YCBCR422_10LE);
			if (!SourceFrames.frm[FrameIndex].imgb)
			{
				return false;
			}
			SourceFrames.frm[FrameIndex].group_id = 1 + FrameIndex;
			SourceFrames.frm[FrameIndex].pbu_type = FrameIndex == 0 ? OAPV_PBU_TYPE_PRIMARY_FRAME : OAPV_PBU_TYPE_NON_PRIMARY_FRAME;
		}

		OutAccessUnit.SetNumZeroed(Encoder.MaxBitStreamBytes);
		oapv_bitb_t BitStream;
		FMemory::Memzero(&BitStream, sizeof(BitStream));
		BitStream.addr = OutAccessUnit.GetData();
		BitStream.bsize = static_cast<int>(OutAccessUnit.Num());

		oapve_stat_t EncodeStat;
		FMemory::Memzero(&EncodeStat, sizeof(EncodeStat));
		FApvFrames ReconstructedFrames;
		if (!OAPV_SUCCEEDED(oapve_encode(Encoder.eid, &SourceFrames, Encoder.mid, &BitStream, &EncodeStat, &ReconstructedFrames)))
		{
			return false;
		}
		OutAccessUnit.SetNum(EncodeStat.write);
		return true;
	}

	/** Splits an access unit (raw_bitstream_access_unit) into its PBUs, each without its pbu_size field. */
	static TArray<TArray<uint8>> SplitPbus(TConstArrayView64<uint8> InAccessUnit)
	{
		TArray<TArray<uint8>> Pbus;
		int64 Offset = 8;	// au_size, signature
		while (Offset + 4 <= InAccessUnit.Num())
		{
			const uint32 PbuSize = (uint32(InAccessUnit[Offset]) << 24) | (uint32(InAccessUnit[Offset + 1]) << 16)
				| (uint32(InAccessUnit[Offset + 2]) << 8) | uint32(InAccessUnit[Offset + 3]);
			Offset += 4;
			Pbus.Emplace(InAccessUnit.GetData() + Offset, static_cast<int32>(PbuSize));
			Offset += PbuSize;
		}
		return Pbus;
	}

	/** Makes an access unit (raw_bitstream_access_unit) from PBUs given without their pbu_size field. */
	static TArray64<uint8> MakeAccessUnit(const TArray<TArray<uint8>>& InPbus)
	{
		uint32 AccessUnitSize = 4;	// signature
		for (const TArray<uint8>& Pbu : InPbus)
		{
			AccessUnitSize += 4 + Pbu.Num();
		}

		TArray64<uint8> AccessUnit;
		AccessUnit.Reserve(4 + AccessUnitSize);
		FMemoryWriter64 Writer(AccessUnit);
		Writer.SetByteSwapping(true);
		uint32 Signature = Apv1Signature;
		Writer << AccessUnitSize << Signature;
		for (const TArray<uint8>& Pbu : InPbus)
		{
			uint32 PbuSize = Pbu.Num();
			Writer << PbuSize;
			Writer.Serialize(const_cast<uint8*>(Pbu.GetData()), Pbu.Num());
		}
		return AccessUnit;
	}

	/** Copy of a PBU with another pbu_type (the first byte of its pbu_header). */
	static TArray<uint8> WithPbuType(const TArray<uint8>& InPbu, uint8 InPbuType)
	{
		TArray<uint8> Pbu = InPbu;
		Pbu[0] = InPbuType;
		return Pbu;
	}

	/** Parses the frame headers of an access unit with the APV parser. */
	static bool ParseFrameHeaders(TConstArrayView64<uint8> InAccessUnit, TArray<FApvParserFrameHeader>& OutFrameHeaders)
	{
		FMemoryReaderView Reader(MakeMemoryView(InAccessUnit.GetData(), static_cast<uint64>(InAccessUnit.Num())));
		FApvBitReader BitReader(FString(), &Reader);
		FApvAccessUnitHeader AccessUnitHeader;
		AccessUnitHeader.Read(BitReader);
		return FApvParser::ParseFrameInfo(BitReader, AccessUnitHeader, OutFrameHeaders);
	}

	/** An APVDecoderConfigurationRecord's fields, named as in the APV ISOBMFF binding. */
	struct FParsedFrameInfo
	{
		uint32 ReservedZero6Bits = 0;
		uint32 ColorDescriptionPresentFlag = 0;
		uint32 CaptureTimeDistanceIgnored = 0;
		uint32 ProfileIdc = 0;
		uint32 LevelIdc = 0;
		uint32 BandIdc = 0;
		uint32 FrameWidth = 0;
		uint32 FrameHeight = 0;
		uint32 ChromaFormatIdc = 0;
		uint32 BitDepthMinus8 = 0;
		uint32 CaptureTimeDistance = 0;
		uint32 ColorPrimaries = 0;
		uint32 TransferCharacteristics = 0;
		uint32 MatrixCoefficients = 0;
		uint32 FullRangeFlag = 0;
		uint32 ReservedZero7Bits = 0;
	};

	struct FParsedEntry
	{
		uint32 PbuType = 0;
		TArray<FParsedFrameInfo> FrameInfos;
	};

	struct FParsedRecord
	{
		uint32 ConfigurationVersion = 0;
		TArray<FParsedEntry> Entries;
	};

	/**
	 * Reads an APVDecoderConfigurationRecord field by field, at the bit widths of the APV ISOBMFF binding.
	 * Returns false if the fields don't end exactly at the end of the record.
	 */
	static bool ParseRecord(const TArray<uint8>& InRecord, FParsedRecord& OutRecord)
	{
		FMemoryReaderView Reader(MakeMemoryView(InRecord.GetData(), static_cast<uint64>(InRecord.Num())));
		FApvBitReader Bits(FString(), &Reader);

		OutRecord.ConfigurationVersion = Bits.ReadBits(8);
		const uint32 NumberOfConfigurationEntry = Bits.ReadBits(8);
		for (uint32 EntryIndex = 0; EntryIndex < NumberOfConfigurationEntry && Bits.Tell() <= InRecord.Num(); ++EntryIndex)
		{
			FParsedEntry& Entry = OutRecord.Entries.AddDefaulted_GetRef();
			Entry.PbuType = Bits.ReadBits(8);
			const uint32 NumberOfFrameInfo = Bits.ReadBits(8);
			for (uint32 InfoIndex = 0; InfoIndex < NumberOfFrameInfo && Bits.Tell() <= InRecord.Num(); ++InfoIndex)
			{
				FParsedFrameInfo& Info = Entry.FrameInfos.AddDefaulted_GetRef();
				Info.ReservedZero6Bits = Bits.ReadBits(6);
				Info.ColorDescriptionPresentFlag = Bits.ReadBits(1);
				Info.CaptureTimeDistanceIgnored = Bits.ReadBits(1);
				Info.ProfileIdc = Bits.ReadBits(8);
				Info.LevelIdc = Bits.ReadBits(8);
				Info.BandIdc = Bits.ReadBits(8);
				Info.FrameWidth = Bits.ReadBits(32);
				Info.FrameHeight = Bits.ReadBits(32);
				Info.ChromaFormatIdc = Bits.ReadBits(4);
				Info.BitDepthMinus8 = Bits.ReadBits(4);
				Info.CaptureTimeDistance = Bits.ReadBits(8);
				if (Info.ColorDescriptionPresentFlag)
				{
					Info.ColorPrimaries = Bits.ReadBits(8);
					Info.TransferCharacteristics = Bits.ReadBits(8);
					Info.MatrixCoefficients = Bits.ReadBits(8);
					Info.FullRangeFlag = Bits.ReadBits(1);
					Info.ReservedZero7Bits = Bits.ReadBits(7);
				}
			}
		}
		// The bit reader returns zeros past the end, which moves Tell() past the record.
		return Bits.Tell() == InRecord.Num();
	}

	/** Lists the fields of a record's frame info that don't restate the frame header, or returns an empty string. */
	static FString DescribeMismatches(const FParsedFrameInfo& InInfo, const FApvParserFrameHeader& InFrame)
	{
		const FApvFrameHeader& Header = InFrame.FrameHeader;
		TArray<FString> Mismatches;
		auto Check = [&Mismatches](const TCHAR* InField, uint32 InRecordValue, uint32 InExpectedValue)
		{
			if (InRecordValue != InExpectedValue)
			{
				Mismatches.Add(FString::Printf(TEXT("%s is %u, expected %u"), InField, InRecordValue, InExpectedValue));
			}
		};
		Check(TEXT("reserved_zero_6bits"), InInfo.ReservedZero6Bits, 0);
		Check(TEXT("color_description_present_flag"), InInfo.ColorDescriptionPresentFlag, Header.ColorDescriptionPresentFlag);
		Check(TEXT("capture_time_distance_ignored"), InInfo.CaptureTimeDistanceIgnored, 1);
		Check(TEXT("profile_idc"), InInfo.ProfileIdc, Header.FrameInfo.ProfileIdc);
		Check(TEXT("level_idc"), InInfo.LevelIdc, Header.FrameInfo.LevelIdc);
		Check(TEXT("band_idc"), InInfo.BandIdc, Header.FrameInfo.BandIdc);
		Check(TEXT("frame_width"), InInfo.FrameWidth, Header.FrameInfo.Width);
		Check(TEXT("frame_height"), InInfo.FrameHeight, Header.FrameInfo.Height);
		Check(TEXT("chroma_format_idc"), InInfo.ChromaFormatIdc, Header.FrameInfo.ChromaFormatIdc);
		Check(TEXT("bit_depth_minus8"), InInfo.BitDepthMinus8, Header.FrameInfo.BitDepth - 8u);
		Check(TEXT("capture_time_distance"), InInfo.CaptureTimeDistance, Header.FrameInfo.CaptureTimeDistance);
		if (Header.ColorDescriptionPresentFlag)
		{
			Check(TEXT("color_primaries"), InInfo.ColorPrimaries, Header.ColorDescription.ColorPrimaries);
			Check(TEXT("transfer_characteristics"), InInfo.TransferCharacteristics, Header.ColorDescription.TransferCharacteristic);
			Check(TEXT("matrix_coefficients"), InInfo.MatrixCoefficients, Header.ColorDescription.MatrixCoefficients);
			Check(TEXT("full_range_flag"), InInfo.FullRangeFlag, Header.ColorDescription.FullRangeFlag);
			Check(TEXT("reserved_zero_7bits"), InInfo.ReservedZero7Bits, 0);
		}
		return FString::Join(Mismatches, TEXT("; "));
	}
}

TEST_CLASS(FApvMediaDecoderConfigurationTests, "System.Plugins.TmvMedia.ApvMedia.DecoderConfiguration")
{
	TEST_METHOD(PrimaryFrameGivesOneEntryThatRestatesItsHeader)
	{
		using namespace UE::ApvMedia;
		using namespace UE::ApvMedia::Tests;

		TArray64<uint8> AccessUnit;
		int32 NumFrames = 0;
		ASSERT_THAT(IsTrue(EncodeAccessUnit(false, AccessUnit, NumFrames)));
		TArray<FApvParserFrameHeader> Frames;
		ASSERT_THAT(IsTrue(ParseFrameHeaders(AccessUnit, Frames)));
		ASSERT_THAT(AreEqual(1, Frames.Num()));
		ASSERT_THAT(IsTrue(Frames[0].FrameHeader.ColorDescriptionPresentFlag != 0));

		FTmvMediaCodecConfiguration Configuration;
		ASSERT_THAT(IsTrue(MakeDecoderConfiguration(AccessUnit, Configuration)));

		FParsedRecord Record;
		ASSERT_THAT(IsTrue(ParseRecord(Configuration.DecoderConfigurationRecord, Record)));
		ASSERT_THAT(AreEqual(1u, Record.ConfigurationVersion));
		ASSERT_THAT(AreEqual(1, Record.Entries.Num()));
		ASSERT_THAT(AreEqual(static_cast<uint32>(OAPV_PBU_TYPE_PRIMARY_FRAME), Record.Entries[0].PbuType));
		ASSERT_THAT(AreEqual(1, Record.Entries[0].FrameInfos.Num()));
		ASSERT_THAT(AreEqual(FString(), DescribeMismatches(Record.Entries[0].FrameInfos[0], Frames[0])));

		// The color description is the primary frame's.
		const FApvColorDescription& FrameColor = Frames[0].FrameHeader.ColorDescription;
		ASSERT_THAT(IsTrue(Configuration.ColorDescription.IsSet()));
		ASSERT_THAT(AreEqual(FrameColor.ColorPrimaries, Configuration.ColorDescription->ColorPrimaries));
		ASSERT_THAT(AreEqual(FrameColor.TransferCharacteristic, Configuration.ColorDescription->TransferCharacteristics));
		ASSERT_THAT(AreEqual(FrameColor.MatrixCoefficients, Configuration.ColorDescription->MatrixCoefficients));
		ASSERT_THAT(AreEqual(FrameColor.FullRangeFlag != 0, Configuration.ColorDescription->bFullRange));
	}

	TEST_METHOD(MipsAreListedAsNonPrimaryFrameInfosInOrder)
	{
		using namespace UE::ApvMedia;
		using namespace UE::ApvMedia::Tests;

		TArray64<uint8> AccessUnit;
		int32 NumFrames = 0;
		ASSERT_THAT(IsTrue(EncodeAccessUnit(true, AccessUnit, NumFrames)));
		ASSERT_THAT(IsTrue(NumFrames > 2));
		TArray<FApvParserFrameHeader> Frames;
		ASSERT_THAT(IsTrue(ParseFrameHeaders(AccessUnit, Frames)));
		ASSERT_THAT(AreEqual(NumFrames, Frames.Num()));

		FTmvMediaCodecConfiguration Configuration;
		ASSERT_THAT(IsTrue(MakeDecoderConfiguration(AccessUnit, Configuration)));

		FParsedRecord Record;
		ASSERT_THAT(IsTrue(ParseRecord(Configuration.DecoderConfigurationRecord, Record)));
		ASSERT_THAT(AreEqual(2, Record.Entries.Num()));
		ASSERT_THAT(AreEqual(static_cast<uint32>(OAPV_PBU_TYPE_PRIMARY_FRAME), Record.Entries[0].PbuType));
		ASSERT_THAT(AreEqual(1, Record.Entries[0].FrameInfos.Num()));
		ASSERT_THAT(AreEqual(FString(), DescribeMismatches(Record.Entries[0].FrameInfos[0], Frames[0])));
		ASSERT_THAT(AreEqual(static_cast<uint32>(OAPV_PBU_TYPE_NON_PRIMARY_FRAME), Record.Entries[1].PbuType));
		ASSERT_THAT(AreEqual(NumFrames - 1, Record.Entries[1].FrameInfos.Num()));
		for (int32 MipIndex = 1; MipIndex < NumFrames; ++MipIndex)
		{
			ASSERT_THAT(AreEqual(FString(), DescribeMismatches(Record.Entries[1].FrameInfos[MipIndex - 1], Frames[MipIndex])));
		}
	}

	TEST_METHOD(IdenticalFrameHeadersAreListedOnce)
	{
		using namespace UE::ApvMedia;
		using namespace UE::ApvMedia::Tests;

		TArray64<uint8> EncodedAccessUnit;
		int32 NumFrames = 0;
		ASSERT_THAT(IsTrue(EncodeAccessUnit(false, EncodedAccessUnit, NumFrames)));
		const TArray<TArray<uint8>> Pbus = SplitPbus(EncodedAccessUnit);
		ASSERT_THAT(AreEqual(1, Pbus.Num()));

		// Two primary frames with the same frame header.
		const TArray64<uint8> AccessUnit = MakeAccessUnit({ Pbus[0], Pbus[0] });

		FTmvMediaCodecConfiguration Configuration;
		ASSERT_THAT(IsTrue(MakeDecoderConfiguration(AccessUnit, Configuration)));
		FParsedRecord Record;
		ASSERT_THAT(IsTrue(ParseRecord(Configuration.DecoderConfigurationRecord, Record)));
		ASSERT_THAT(AreEqual(1, Record.Entries.Num()));
		ASSERT_THAT(AreEqual(1, Record.Entries[0].FrameInfos.Num()));
	}

	TEST_METHOD(FramesAreGroupedByPbuTypeInOrderOfAppearance)
	{
		using namespace UE::ApvMedia;
		using namespace UE::ApvMedia::Tests;

		TArray64<uint8> EncodedAccessUnit;
		int32 NumFrames = 0;
		ASSERT_THAT(IsTrue(EncodeAccessUnit(false, EncodedAccessUnit, NumFrames)));
		const TArray<TArray<uint8>> Pbus = SplitPbus(EncodedAccessUnit);
		ASSERT_THAT(AreEqual(1, Pbus.Num()));

		// Non-primary, primary, non-primary: two entries, the non-primary one first, each with one frame info.
		const TArray<uint8> NonPrimary = WithPbuType(Pbus[0], OAPV_PBU_TYPE_NON_PRIMARY_FRAME);
		const TArray64<uint8> AccessUnit = MakeAccessUnit({ NonPrimary, Pbus[0], NonPrimary });

		FTmvMediaCodecConfiguration Configuration;
		ASSERT_THAT(IsTrue(MakeDecoderConfiguration(AccessUnit, Configuration)));
		FParsedRecord Record;
		ASSERT_THAT(IsTrue(ParseRecord(Configuration.DecoderConfigurationRecord, Record)));
		ASSERT_THAT(AreEqual(2, Record.Entries.Num()));
		ASSERT_THAT(AreEqual(static_cast<uint32>(OAPV_PBU_TYPE_NON_PRIMARY_FRAME), Record.Entries[0].PbuType));
		ASSERT_THAT(AreEqual(1, Record.Entries[0].FrameInfos.Num()));
		ASSERT_THAT(AreEqual(static_cast<uint32>(OAPV_PBU_TYPE_PRIMARY_FRAME), Record.Entries[1].PbuType));
		ASSERT_THAT(AreEqual(1, Record.Entries[1].FrameInfos.Num()));
	}

	TEST_METHOD(DataThatIsNotAnAccessUnitIsRejected)
	{
		TestRunner->AddExpectedErrorPlain(TEXT("MakeDecoderConfiguration: the access unit size"), EAutomationExpectedErrorFlags::Contains, 1);

		TArray<uint8> NotAnAccessUnit;
		NotAnAccessUnit.SetNumZeroed(32);

		// A configuration that held another stream's values comes back empty.
		FTmvMediaCodecConfiguration Configuration;
		Configuration.DecoderConfigurationRecord = { 0x01, 0x00 };
		Configuration.ColorDescription.Emplace();
		ASSERT_THAT(IsFalse(UE::ApvMedia::MakeDecoderConfiguration(NotAnAccessUnit, Configuration)));
		ASSERT_THAT(IsTrue(Configuration.DecoderConfigurationRecord.IsEmpty()));
		ASSERT_THAT(IsFalse(Configuration.ColorDescription.IsSet()));
	}

	TEST_METHOD(FramePbuTooSmallForItsHeaderIsRejected)
	{
		TestRunner->AddExpectedErrorPlain(TEXT("Frame pbu too small"), EAutomationExpectedErrorFlags::Contains, 1);
		TestRunner->AddExpectedErrorPlain(TEXT("MakeDecoderConfiguration: couldn't parse"), EAutomationExpectedErrorFlags::Contains, 1);

		// A primary frame PBU of 4 bytes: its pbu_header only.
		const TArray64<uint8> TruncatedAccessUnit = UE::ApvMedia::Tests::MakeAccessUnit({ { OAPV_PBU_TYPE_PRIMARY_FRAME, 0x00, 0x00, 0x00 } });

		FTmvMediaCodecConfiguration Configuration;
		ASSERT_THAT(IsFalse(UE::ApvMedia::MakeDecoderConfiguration(TruncatedAccessUnit, Configuration)));
		ASSERT_THAT(IsTrue(Configuration.DecoderConfigurationRecord.IsEmpty()));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
