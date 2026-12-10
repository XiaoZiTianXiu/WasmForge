// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/UnrealMathUtility.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameTime.h"
#include "SequencerScriptingAccess.h"

namespace UE::SequencerScripting::Private
{
	/**
	 * Converts a display-rate frame to ticks. Raises a script error and returns false when the result cannot be stored
	 * in a frame number, which also leaves headroom for the arithmetic done on ticks afterwards.
	 */
	inline bool TryConvertDisplayFrameToTicks(int32 DisplayFrame, FFrameRate DisplayRate, FFrameRate TickResolution, FFrameNumber& OutTick)
	{
		const double Ticks = static_cast<double>(DisplayFrame) * TickResolution.AsDecimal() / DisplayRate.AsDecimal();
		if (FMath::Abs(Ticks) > static_cast<double>(MAX_int32) / 2.0)
		{
			RaiseScriptingChannelError(TEXT("The frame range is too large for the sequence tick resolution"));
			return false;
		}
		OutTick = ConvertFrameTime(FFrameTime(DisplayFrame), DisplayRate, TickResolution).FrameNumber;
		return true;
	}
}
