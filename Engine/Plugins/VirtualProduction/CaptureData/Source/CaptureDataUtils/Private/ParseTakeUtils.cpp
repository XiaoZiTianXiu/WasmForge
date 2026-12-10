// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ParseTakeUtils.h"

#include "CoreTypes.h"
#include "Containers/Array.h"

FTimecode ParseTimecode(const FString& InTimecodeString)
{
	TArray<FString> ParsedStringArray;
	InTimecodeString.ParseIntoArray(ParsedStringArray, TEXT(":"));

	if (ParsedStringArray.Num() != 4 && ParsedStringArray.Num() != 3)
	{
		return FTimecode(0, 0, 0, 0, false);
	}

	int32 Hours = FCString::Atoi(*ParsedStringArray[0]);
	int32 Minutes = FCString::Atoi(*ParsedStringArray[1]);

	int32 Seconds = 0;
	int32 Frames = 0;
	bool bIsFrameDrop = ParsedStringArray[2].Contains(TEXT(";"));
	if (bIsFrameDrop)
	{
		// ParsedStringArray[2] == 00;00
		TArray<FString> SecondsAndFrames;
		ParsedStringArray[2].ParseIntoArray(SecondsAndFrames, TEXT(";"));

		if (SecondsAndFrames.Num() != 2)
		{
			return FTimecode(0, 0, 0, 0, false);
		}

		Seconds = FCString::Atoi(*SecondsAndFrames[0]);
		Frames = FCString::Atoi(*SecondsAndFrames[1]);
	}
	else
	{
		Seconds = FCString::Atoi(*ParsedStringArray[2]);
		Frames = FCString::Atoi(*ParsedStringArray[3]);
	}

	return FTimecode(Hours, Minutes, Seconds, Frames, bIsFrameDrop);
}

// Quantizes a measured frame rate onto the nearest whole or NTSC rate. Rounds to the
// nearest whole rate N, and only for the NTSC pull-down families (24/30/48/60 and
// the high-speed 120/240) also considers N's pull-down (N*1000/1001), keeping
// whichever the input is closer to. So 30.0 -> 30, 29.97 -> 30000/1001, and a
// fractional average such as 30.08 -> 30 rather than being rounded up to ~31. The
// pull-down is an NTSC-specific artifact, so PAL/whole rates like 25/50/100 never
// get one - a slightly-low 49.96 snaps to 50, not a nonexistent 50000/1001. Keeping
// the result on a whole or NTSC rate is what lets timecode and cross-stream frame
// matching downstream stay valid.
FFrameRate ConvertFrameRate(double InFrameRate)
{
	// Guard the rounded value, not the raw input: a positive rate below 0.5 fps also rounds
	// to zero. Return the invalid FFrameRate(0, 1000) so downstream positive-numerator checks
	// reject it rather than treating a bad input as a real rate.
	const int32 Nearest = FMath::RoundToInt(InFrameRate);

	if (Nearest <= 0)
	{
		return FFrameRate(0, 1000);
	}

	// The 1000/1001 pull-down exists only for the NTSC rate families (24/30/60 and
	// their film/high-speed multiples), never for PAL/whole rates like 25/50/100.
	// Only these integers get a pull-down candidate; every other rate snaps whole.
	static const TSet<int32> NtscPullDownFamilyFps = { 24, 30, 48, 60, 120, 240 };

	if (NtscPullDownFamilyFps.Contains(Nearest))
	{
		const double WholeDelta = FMath::Abs(InFrameRate - Nearest);
		const double NtscDelta = FMath::Abs(InFrameRate - Nearest * 1000.0 / 1001.0);
		return FFrameRate(Nearest * 1000, WholeDelta <= NtscDelta ? 1000 : 1001);
	}

	return FFrameRate(Nearest * 1000, 1000);
}