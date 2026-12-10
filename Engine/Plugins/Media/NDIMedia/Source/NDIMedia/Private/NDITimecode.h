// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/Optional.h"

struct FFrameRate;
struct FTimecode;

namespace UE::NDIMedia
{
	/** Converts a timecode to an NDI timecode, which counts 100 ns intervals. */
	int64 ToNDITimecode(const FTimecode& InTimecode, const FFrameRate& InFrameRate);

	/**
	 * Converts an NDI timecode, which counts 100 ns intervals, to the timecode of the time of day it holds.
	 * @param bInDropFrame Whether to use drop frame, if InFrameRate supports it, since NDI timecodes do not carry the format.
	 * @return Unset for NDIlib_send_timecode_synthesize, which marks a frame sent without a timecode, or for an invalid frame rate.
	 */
	TOptional<FTimecode> FromNDITimecode(int64 InNDITimecode, const FFrameRate& InFrameRate, bool bInDropFrame);

	/** Converts an NDI timecode as above, with drop frame as FTimecode::UseDropFormatTimecode(InFrameRate) gives. */
	TOptional<FTimecode> FromNDITimecode(int64 InNDITimecode, const FFrameRate& InFrameRate);
}
