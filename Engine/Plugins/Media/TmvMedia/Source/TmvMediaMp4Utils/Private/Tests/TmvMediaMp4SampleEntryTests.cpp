// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Encoder/TmvMediaCodecConfiguration.h"
#include "MP4Utilities.h"
#include "TmvMediaMp4SampleEntry.h"

/**
 * Tests of how the MP4 muxer frames a codec configuration in a sample entry. 'apv1' stands for a format with a known
 * ISOBMFF binding (the APV one); the APV record itself is tested in ApvMedia.
 */
TEST_CLASS(FTmvMediaMp4SampleEntryTests, "System.Plugins.TmvMedia.Mp4Utils.SampleEntry")
{
	static constexpr uint32 Apv1 = MP4Utilities::MakeBoxAtom('a', 'p', 'v', '1');

	TEST_METHOD(ApvRecordIsFramedAsAnApvcFullBox)
	{
		FTmvMediaCodecConfiguration Configuration;
		Configuration.DecoderConfigurationRecord = { 0x01, 0x00 };

		TArray<TArray<uint8>> Boxes;
		FString Error;
		ASSERT_THAT(IsTrue(UE::TmvMedia::Mp4::AppendCodecConfigurationBoxes(Apv1, Configuration, Boxes, Error)));
		ASSERT_THAT(AreEqual(1, Boxes.Num()));

		// size 14, 'apvC', version 0 and flags 0, then the record.
		const TArray<uint8> Expected = { 0x00, 0x00, 0x00, 0x0E, 'a', 'p', 'v', 'C', 0x00, 0x00, 0x00, 0x00, 0x01, 0x00 };
		ASSERT_THAT(IsTrue(Boxes[0] == Expected));
	}

	TEST_METHOD(ColorDescriptionIsWrittenAsAnNclxColrBoxForAnyFormat)
	{
		// colr doesn't depend on the codec's binding: use a format that has none.
		const uint32 FormatWithoutBinding = MP4Utilities::MakeBoxAtom('a', 'v', 'c', '1');
		FTmvMediaCodecConfiguration Configuration;
		FTmvMediaCodecColorDescription& Color = Configuration.ColorDescription.Emplace();
		Color.ColorPrimaries = 9;
		Color.TransferCharacteristics = 16;
		Color.MatrixCoefficients = 9;
		Color.bFullRange = true;

		TArray<TArray<uint8>> Boxes;
		FString Error;
		ASSERT_THAT(IsTrue(UE::TmvMedia::Mp4::AppendCodecConfigurationBoxes(FormatWithoutBinding, Configuration, Boxes, Error)));
		ASSERT_THAT(AreEqual(1, Boxes.Num()));

		const TArray<uint8> Expected = { 0x00, 0x00, 0x00, 0x13, 'c', 'o', 'l', 'r', 'n', 'c', 'l', 'x',
			0x00, 0x09, 0x00, 0x10, 0x00, 0x09, 0x80 };
		ASSERT_THAT(IsTrue(Boxes[0] == Expected));
	}

	TEST_METHOD(RecordOfAFormatWithNoKnownBindingIsRefused)
	{
		FTmvMediaCodecConfiguration Configuration;
		Configuration.DecoderConfigurationRecord = { 0x01 };

		TArray<TArray<uint8>> Boxes;
		FString Error;
		ASSERT_THAT(IsFalse(UE::TmvMedia::Mp4::AppendCodecConfigurationBoxes(MP4Utilities::MakeBoxAtom('x', 'x', 'x', 'x'), Configuration, Boxes, Error)));
		ASSERT_THAT(IsTrue(Boxes.IsEmpty()));
		ASSERT_THAT(IsFalse(Error.IsEmpty()));
	}

	TEST_METHOD(BoxAlreadyInTheSampleEntryIsNotAddedAgain)
	{
		FTmvMediaCodecConfiguration Configuration;
		Configuration.DecoderConfigurationRecord = { 0x01, 0x00 };

		// An apvC copied from a demuxed track.
		TArray<TArray<uint8>> Boxes = { { 0x00, 0x00, 0x00, 0x0E, 'a', 'p', 'v', 'C', 0x00, 0x00, 0x00, 0x00, 0x01, 0x00 } };
		FString Error;
		ASSERT_THAT(IsTrue(UE::TmvMedia::Mp4::AppendCodecConfigurationBoxes(Apv1, Configuration, Boxes, Error)));
		ASSERT_THAT(AreEqual(1, Boxes.Num()));
	}

	TEST_METHOD(ApvCompressorNameIsApvCoding)
	{
		// The APV ISOBMFF binding requires this compressorname.
		ASSERT_THAT(AreEqual(FString(TEXT("APV Coding")), UE::TmvMedia::Mp4::GetBindingCompressorName(Apv1)));
		ASSERT_THAT(IsTrue(UE::TmvMedia::Mp4::GetBindingCompressorName(MP4Utilities::MakeBoxAtom('a', 'v', 'c', '1')).IsEmpty()));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
