// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameRate.h"
#include "Misc/Timecode.h"
#include "NDITimecode.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDITimecodeConversionTest, "System.Plugins.NDIMedia.Timecode.Conversion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDITimecodeConversionTest::RunTest(const FString& Parameters)
{
	using UE::NDIMedia::ToNDITimecode;

	TestEqual(TEXT("Zero is zero"), ToNDITimecode(FTimecode(0, 0, 0, 0, false), FFrameRate(30, 1)), int64(0));

	// 4 frames of 333,333 ticks (1/30 s truncated to 100 ns), plus 3 s, 2 min and 1 h.
	TestEqual(TEXT("Non-drop-frame timecode counts each field"), ToNDITimecode(FTimecode(1, 2, 3, 4, false), FFrameRate(30, 1)), int64(37231333332));

	// Drop-frame 00:01:00;02 is frame 1800, because ;00 and ;01 are skipped at minute 1.
	// At 30000/1001 fps that is 60.06 s.
	TestEqual(TEXT("Drop-frame timecode skips the dropped frame numbers"), ToNDITimecode(FTimecode(0, 1, 0, 2, true), FFrameRate(30000, 1001)), int64(600600000));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDITimecodeFromNDITest, "System.Plugins.NDIMedia.Timecode.FromNDI", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDITimecodeFromNDITest::RunTest(const FString& Parameters)
{
	using UE::NDIMedia::FromNDITimecode;

	// Compares unequal to every converted timecode, so an unset result fails the checks below.
	const FTimecode Unset(-1, -1, -1, -1, false);

	// The values of the conversion test above, converted back.
	const FTimecode NonDropFrame = FromNDITimecode(37231333332, FFrameRate(30, 1), true).Get(Unset);
	TestEqual(TEXT("Non-drop-frame timecode"), NonDropFrame, FTimecode(1, 2, 3, 4, false));
	TestFalse(TEXT("Non-drop-frame timecode is not drop frame"), NonDropFrame.bDropFrameFormat);

	const FTimecode DropFrame = FromNDITimecode(600600000, FFrameRate(30000, 1001), true).Get(Unset);
	TestEqual(TEXT("Drop-frame timecode"), DropFrame, FTimecode(0, 1, 0, 2, true));
	TestTrue(TEXT("Drop-frame timecode is drop frame"), DropFrame.bDropFrameFormat);

	// 25 h wraps to 1 h, since NDI timecodes from the time of day roll over at midnight.
	TestEqual(TEXT("Timecode past a day rolls over"), FromNDITimecode(25ll * 3600 * 10000000, FFrameRate(30, 1)).Get(Unset), FTimecode(1, 0, 0, 0, false));
	TestEqual(TEXT("Negative timecode counts back from midnight"), FromNDITimecode(-3600ll * 10000000, FFrameRate(30, 1)).Get(Unset), FTimecode(23, 0, 0, 0, false));

	// Within half a frame of midnight rounds to the next day. A drop-frame day holds 2589408 frames, three fewer than
	// the 2589411 frames that a day rounds to at 30000/1001.
	const int64 JustBeforeMidnight = 24ll * 3600 * 10000000 - 1;
	TestEqual(TEXT("End of the day rolls over"), FromNDITimecode(JustBeforeMidnight, FFrameRate(30, 1)).Get(Unset), FTimecode(0, 0, 0, 0, false));
	TestEqual(TEXT("End of the day rolls over in drop frame"), FromNDITimecode(JustBeforeMidnight, FFrameRate(30000, 1001), true).Get(Unset), FTimecode(0, 0, 0, 3, true));
	TestEqual(TEXT("End of the day rolls over at a fractional rate"), FromNDITimecode(JustBeforeMidnight, FFrameRate(24000, 1001)).Get(Unset), FTimecode(0, 0, 0, 0, false));

	// Non-drop timecodes at fractional rates round trip, so receivers get back the timecode of the frames Unreal sent,
	// including at the rates that support drop frame.

	for (const FFrameRate& Rate : { FFrameRate(24000, 1001), FFrameRate(30000, 1001), FFrameRate(60000, 1001) })
	{
		const int32 LastFrame = FMath::CeilToInt32(Rate.AsDecimal()) - 1;
		for (const FTimecode& Timecode : { FTimecode(1, 0, 0, 0, false), FTimecode(23, 59, 59, LastFrame, false), FTimecode(12, 34, 56, 12, false) })
		{
			const FTimecode RoundTrip = FromNDITimecode(UE::NDIMedia::ToNDITimecode(Timecode, Rate), Rate, false).Get(Unset);
			TestEqual(FString::Printf(TEXT("%s round trips at %s"), *Timecode.ToString(), *Rate.ToPrettyText().ToString()), RoundTrip, Timecode);
			TestFalse(FString::Printf(TEXT("%s stays non-drop at %s"), *Timecode.ToString(), *Rate.ToPrettyText().ToString()), RoundTrip.bDropFrameFormat);
		}
	}

	const FFrameRate Rate2997(30000, 1001);
	const TOptional<FTimecode> Default = FromNDITimecode(600600000, Rate2997);
	TestTrue(TEXT("The default conversion gives a timecode"), Default.IsSet());
	TestEqual(TEXT("Drop frame follows the engine by default"), Default.Get(Unset).bDropFrameFormat, FTimecode::UseDropFormatTimecode(Rate2997));

	TestFalse(TEXT("NDIlib_send_timecode_synthesize has no timecode"), FromNDITimecode(TNumericLimits<int64>::Max(), FFrameRate(30, 1)).IsSet());
	TestFalse(TEXT("An invalid frame rate has no timecode"), FromNDITimecode(0, FFrameRate(0, 1)).IsSet());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
