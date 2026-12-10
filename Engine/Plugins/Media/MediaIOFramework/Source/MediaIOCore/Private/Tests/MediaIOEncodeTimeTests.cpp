// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "MediaIOCoreEncodeTime.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIOEncodeTimeP216Test, "Plugins.MediaIO.EncodeTime.P216",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMediaIOEncodeTimeP216Test::RunTest(const FString&)
{
	// Wide enough for the eleven 32-pixel characters, with a pitch larger than the row to cover the padding.
	constexpr uint32 Width = 400;
	constexpr uint32 Height = 60;
	constexpr uint32 Pitch = Width * sizeof(uint16) + 32;
	constexpr uint16 Untouched = 0x1234;
	constexpr uint16 Black = 64 << 6;
	constexpr uint16 White = 940 << 6;
	constexpr uint16 NeutralChroma = 512 << 6;

	// A Y plane followed by a CbCr plane, plus one more row so writes past the CbCr plane would show.
	TArray<uint16> Frame;
	Frame.Init(Untouched, (Pitch / sizeof(uint16)) * (Height * 2 + 1));
	auto Luma = [&Frame](uint32 X, uint32 Y) { return Frame[(Pitch / sizeof(uint16)) * Y + X]; };
	auto Chroma = [&Frame](uint32 X, uint32 Y) { return Frame[(Pitch / sizeof(uint16)) * (Height + Y) + X]; };

	FMediaIOCoreEncodeTime EncodeTime(EMediaIOCoreEncodePixelFormat::YUVP216, Frame.GetData(), Pitch, Width, Height);
	EncodeTime.Render(12, 34, 56, 18);

	// Characters are 8x11 pixels drawn 4 times larger, so the timecode covers 352x44 pixels.
	int32 NumWhite = 0;
	int32 NumBlack = 0;
	bool bOnlyBlackOrWhite = true;
	bool bChromaNeutral = true;
	for (uint32 Y = 0; Y < 44; ++Y)
	{
		for (uint32 X = 0; X < 352; ++X)
		{
			const uint16 Value = Luma(X, Y);
			NumWhite += (Value == White) ? 1 : 0;
			NumBlack += (Value == Black) ? 1 : 0;
			bOnlyBlackOrWhite &= (Value == White || Value == Black);
			bChromaNeutral &= (Chroma(X, Y) == NeutralChroma);
		}
	}

	TestTrue(TEXT("timecode luma is narrow-range black or white"), bOnlyBlackOrWhite);
	TestTrue(TEXT("timecode has white pixels"), NumWhite > 0);
	TestTrue(TEXT("timecode has black pixels"), NumBlack > 0);
	TestTrue(TEXT("chroma under the timecode is neutral"), bChromaNeutral);
	TestEqual(TEXT("luma right of the timecode untouched"), Luma(352, 0), Untouched);
	TestEqual(TEXT("luma below the timecode untouched"), Luma(0, 44), Untouched);
	TestEqual(TEXT("chroma right of the timecode untouched"), Chroma(352, 0), Untouched);
	TestEqual(TEXT("chroma below the timecode untouched"), Chroma(0, 44), Untouched);
	TestEqual(TEXT("row after the CbCr plane untouched"), Frame[(Pitch / sizeof(uint16)) * Height * 2], Untouched);

	return true;
}

namespace UE::MediaIOCore::EncodeTime::Tests
{
	/**
	 * Draws into an odd width narrower than the timecode, so the timecode reaches the last pixel, whose pair has a Cb
	 * but whose Cr is only in the frame if the pitch has room for it.
	 */
	void TestP216OddWidth(FAutomationTestBase& InTest, uint32 InPitchInSamples)
	{
		constexpr uint32 Width = 351;
		constexpr uint32 Height = 44;
		constexpr uint16 Untouched = 0x1234;
		constexpr uint16 NeutralChroma = 512 << 6;
		const uint32 Pitch = InPitchInSamples * sizeof(uint16);

		// A Y plane followed by a CbCr plane, plus one more row, where the PA16 alpha plane would start.
		TArray<uint16> Frame;
		Frame.Init(Untouched, InPitchInSamples * (Height * 2 + 1));

		FMediaIOCoreEncodeTime EncodeTime(EMediaIOCoreEncodePixelFormat::YUVP216, Frame.GetData(), Pitch, Width, Height);
		EncodeTime.Render(12, 34, 56, 18);

		const uint32 LastPairCb = InPitchInSamples * (Height * 2 - 1) + Width - 1;
		InTest.TestEqual(TEXT("Cb of the last pair is neutral"), Frame[LastPairCb], NeutralChroma);
		if (InPitchInSamples > Width)
		{
			InTest.TestEqual(TEXT("Cr of the last pair is neutral"), Frame[LastPairCb + 1], NeutralChroma);
		}

		bool bRowAfterUntouched = true;
		for (uint32 X = 0; X < InPitchInSamples; ++X)
		{
			bRowAfterUntouched &= (Frame[InPitchInSamples * Height * 2 + X] == Untouched);
		}
		InTest.TestTrue(TEXT("row after the CbCr plane untouched"), bRowAfterUntouched);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIOEncodeTimeP216OddWidthTest, "Plugins.MediaIO.EncodeTime.P216OddWidth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMediaIOEncodeTimeP216OddWidthTest::RunTest(const FString&)
{
	// No row padding, so the last pair has no room for its Cr.
	UE::MediaIOCore::EncodeTime::Tests::TestP216OddWidth(*this, 351);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIOEncodeTimeP216OddWidthPaddedTest, "Plugins.MediaIO.EncodeTime.P216OddWidthPadded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMediaIOEncodeTimeP216OddWidthPaddedTest::RunTest(const FString&)
{
	// The pitch is rounded up to a whole pair, so the last pair has a Cr.
	UE::MediaIOCore::EncodeTime::Tests::TestP216OddWidth(*this, 352);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
