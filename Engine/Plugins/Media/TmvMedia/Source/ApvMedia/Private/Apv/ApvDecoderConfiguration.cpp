// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Apv/ApvDecoderConfiguration.h"

#include "Apv/ApvParser.h"
#include "ApvMediaLog.h"
#include "Encoder/TmvMediaCodecConfiguration.h"
#include "Memory/MemoryView.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace UE::ApvMedia
{
	namespace DecoderConfiguration::Private
	{
		/** The fields of one frame header that the decoder configuration record carries. */
		struct FConfigFrameInfo
		{
			FApvFrameInfo FrameInfo;
			uint8 ColorDescriptionPresentFlag = 0;
			FApvColorDescription ColorDescription;

			bool operator==(const FConfigFrameInfo& InOther) const
			{
				if (ColorDescriptionPresentFlag != InOther.ColorDescriptionPresentFlag
					|| FrameInfo.ProfileIdc != InOther.FrameInfo.ProfileIdc
					|| FrameInfo.LevelIdc != InOther.FrameInfo.LevelIdc
					|| FrameInfo.BandIdc != InOther.FrameInfo.BandIdc
					|| FrameInfo.Width != InOther.FrameInfo.Width
					|| FrameInfo.Height != InOther.FrameInfo.Height
					|| FrameInfo.ChromaFormatIdc != InOther.FrameInfo.ChromaFormatIdc
					|| FrameInfo.BitDepth != InOther.FrameInfo.BitDepth
					|| FrameInfo.CaptureTimeDistance != InOther.FrameInfo.CaptureTimeDistance)
				{
					return false;
				}
				// The color description is only in the record when both frames have one.
				return ColorDescriptionPresentFlag == 0
					|| (ColorDescription.ColorPrimaries == InOther.ColorDescription.ColorPrimaries
						&& ColorDescription.TransferCharacteristic == InOther.ColorDescription.TransferCharacteristic
						&& ColorDescription.MatrixCoefficients == InOther.ColorDescription.MatrixCoefficients
						&& ColorDescription.FullRangeFlag == InOther.ColorDescription.FullRangeFlag);
			}
		};

		struct FConfigEntry
		{
			uint8 PbuType = 0;
			TArray<FConfigFrameInfo> FrameInfos;
		};

		/** Size in bytes of the record MakeRecord writes for these entries. */
		int32 GetRecordSize(const TArray<FConfigEntry>& InEntries)
		{
			constexpr int32 RecordHeaderBytes = 2;		// configurationVersion, number_of_configuration_entry
			constexpr int32 EntryHeaderBytes = 2;		// pbu_type, number_of_frame_info
			constexpr int32 FrameInfoBytes = 14;		// flags byte through capture_time_distance
			constexpr int32 ColorDescriptionBytes = 4;	// color_primaries through full_range_flag

			int32 Size = RecordHeaderBytes;
			for (const FConfigEntry& Entry : InEntries)
			{
				Size += EntryHeaderBytes;
				for (const FConfigFrameInfo& Info : Entry.FrameInfos)
				{
					Size += FrameInfoBytes + (Info.ColorDescriptionPresentFlag ? ColorDescriptionBytes : 0);
				}
			}
			return Size;
		}

		/**
		 * Writes an APVDecoderConfigurationRecord, as the APV ISOBMFF binding specifies it:
		 * https://github.com/AcademySoftwareFoundation/openapv/blob/main/readme/apv_isobmff.md#apv-codec-configuration-box
		 * Comments name the record's fields.
		 */
		TArray<uint8> MakeRecord(const TArray<FConfigEntry>& InEntries)
		{
			TArray<uint8> Record;
			Record.Reserve(GetRecordSize(InEntries));

			FMemoryWriter Writer(Record);
			Writer.SetByteSwapping(true);	// The record is big-endian.
			auto Write = [&Writer](auto InValue) { Writer << InValue; };

			Write(static_cast<uint8>(1));	// configurationVersion
			Write(static_cast<uint8>(InEntries.Num()));	// number_of_configuration_entry
			for (const FConfigEntry& Entry : InEntries)
			{
				Write(Entry.PbuType);	// pbu_type
				Write(static_cast<uint8>(Entry.FrameInfos.Num()));	// number_of_frame_info
				for (const FConfigFrameInfo& Info : Entry.FrameInfos)
				{
					// Each frame header carries its own capture time distance, so readers don't need this record's value.
					constexpr uint8 CaptureTimeDistanceIgnored = 1;
					// reserved_zero_6bits, color_description_present_flag, capture_time_distance_ignored
					Write(static_cast<uint8>((Info.ColorDescriptionPresentFlag << 1) | CaptureTimeDistanceIgnored));
					Write(Info.FrameInfo.ProfileIdc);	// profile_idc
					Write(Info.FrameInfo.LevelIdc);	// level_idc
					Write(Info.FrameInfo.BandIdc);	// band_idc
					Write(Info.FrameInfo.Width);	// frame_width
					Write(Info.FrameInfo.Height);	// frame_height
					// chroma_format_idc, bit_depth_minus8
					Write(static_cast<uint8>((Info.FrameInfo.ChromaFormatIdc << 4) | ((Info.FrameInfo.BitDepth - 8) & 0x0F)));
					Write(Info.FrameInfo.CaptureTimeDistance);	// capture_time_distance
					if (Info.ColorDescriptionPresentFlag)
					{
						Write(Info.ColorDescription.ColorPrimaries);	// color_primaries
						Write(Info.ColorDescription.TransferCharacteristic);	// transfer_characteristics
						Write(Info.ColorDescription.MatrixCoefficients);	// matrix_coefficients
						Write(static_cast<uint8>(Info.ColorDescription.FullRangeFlag << 7));	// full_range_flag, reserved_zero_7bits
					}
				}
			}
			ensure(Record.Num() == GetRecordSize(InEntries));
			return Record;
		}
	}

	bool MakeDecoderConfiguration(TConstArrayView64<uint8> InAccessUnit, FTmvMediaCodecConfiguration& OutConfiguration)
	{
		using namespace DecoderConfiguration::Private;

		OutConfiguration = FTmvMediaCodecConfiguration();

		constexpr int64 AccessUnitSizeBytes = 4;
		if (InAccessUnit.Num() <= AccessUnitSizeBytes)
		{
			UE_LOGF(LogApvMedia, Error, "MakeDecoderConfiguration: the access unit is too small (%lld bytes).", InAccessUnit.Num());
			return false;
		}

		FMemoryReaderView Reader(MakeMemoryView(InAccessUnit.GetData(), static_cast<uint64>(InAccessUnit.Num())));
		FApvBitReader BitReader(FString(), &Reader);

		FApvAccessUnitHeader AccessUnitHeader;
		AccessUnitHeader.Read(BitReader);
		if (AccessUnitHeader.Size <= 0 || AccessUnitHeader.StartOffset + AccessUnitHeader.Size > InAccessUnit.Num())
		{
			UE_LOGF(LogApvMedia, Error, "MakeDecoderConfiguration: the access unit size (%d) doesn't match its data (%lld bytes).", AccessUnitHeader.Size, InAccessUnit.Num());
			return false;
		}

		TArray<FApvParserFrameHeader> FrameHeaders;
		if (!FApvParser::ParseFrameInfo(BitReader, AccessUnitHeader, FrameHeaders))
		{
			UE_LOGF(LogApvMedia, Error, "MakeDecoderConfiguration: couldn't parse the access unit's frame headers.");
			return false;
		}

		TArray<FConfigEntry> Entries;
		for (const FApvParserFrameHeader& ParsedFrame : FrameHeaders)
		{
			FConfigFrameInfo Info;
			Info.FrameInfo = ParsedFrame.FrameHeader.FrameInfo;
			Info.ColorDescriptionPresentFlag = ParsedFrame.FrameHeader.ColorDescriptionPresentFlag;
			Info.ColorDescription = ParsedFrame.FrameHeader.ColorDescription;

			const uint8 PbuType = static_cast<uint8>(ParsedFrame.PbuType);
			FConfigEntry* Entry = Entries.FindByPredicate([PbuType](const FConfigEntry& InEntry) { return InEntry.PbuType == PbuType; });
			if (!Entry)
			{
				Entry = &Entries.AddDefaulted_GetRef();
				Entry->PbuType = PbuType;
			}
			Entry->FrameInfos.AddUnique(Info);
		}

		if (Entries.Num() > MAX_uint8 || Entries.ContainsByPredicate([](const FConfigEntry& InEntry) { return InEntry.FrameInfos.Num() > MAX_uint8; }))
		{
			UE_LOGF(LogApvMedia, Error, "MakeDecoderConfiguration: too many frame variations for a decoder configuration record.");
			return false;
		}

		OutConfiguration.DecoderConfigurationRecord = MakeRecord(Entries);

		const FConfigEntry* PrimaryEntry = Entries.FindByPredicate([](const FConfigEntry& InEntry) { return InEntry.PbuType == OAPV_PBU_TYPE_PRIMARY_FRAME; });
		if (PrimaryEntry && PrimaryEntry->FrameInfos[0].ColorDescriptionPresentFlag)
		{
			const FApvColorDescription& Color = PrimaryEntry->FrameInfos[0].ColorDescription;
			FTmvMediaCodecColorDescription& ColorDescription = OutConfiguration.ColorDescription.Emplace();
			ColorDescription.ColorPrimaries = Color.ColorPrimaries;
			ColorDescription.TransferCharacteristics = Color.TransferCharacteristic;
			ColorDescription.MatrixCoefficients = Color.MatrixCoefficients;
			ColorDescription.bFullRange = Color.FullRangeFlag != 0;
		}
		return true;
	}
}
