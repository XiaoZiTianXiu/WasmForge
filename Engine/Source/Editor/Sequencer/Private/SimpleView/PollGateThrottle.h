// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/PlatformTime.h"

namespace UE::Sequencer::SimpleView
{

/** Simple gate used for throttling various things for performance. */
class FPollGateThrottle
{
public:
	static constexpr double DefaultPollRateHertz = 30.0; // Hertz

	explicit FPollGateThrottle(const double InHertz = DefaultPollRateHertz)
		: ApplyIntervalSeconds(InHertz > 0.0 ? (1.0 / InHertz) : 0.0)
	{}

	void Reset()
	{
		LastApplySeconds = 0.0;

		bHasAppliedOnce = false;
	}

	/** Restarts the throttle interval from completion, so slow work cannot starve paints. Also counts as the first apply. */
	void NotifyApplyComplete()
	{
		LastApplySeconds = FPlatformTime::Seconds();
		bHasAppliedOnce = true;
	}

	/** Returns true if the throttled stage should execute, consuming the gate and restarting the interval. */
	bool ShouldApply()
	{
		const double NowSeconds = FPlatformTime::Seconds();

		// First pass always allowed
		if (!bHasAppliedOnce)
		{
			bHasAppliedOnce = true;
			LastApplySeconds = NowSeconds;
			return true;
		}

		// Normal throttle
		if (ApplyIntervalSeconds <= 0.0
			|| (NowSeconds - LastApplySeconds) >= ApplyIntervalSeconds)
		{
			LastApplySeconds = NowSeconds;
			return true;
		}

		return false;
	}

private:
	/** Minimum seconds between applies, 0 disables throttling */
	double ApplyIntervalSeconds = 0.0;

	/** Time the last apply was granted or completed, whichever came last */
	double LastApplySeconds = 0.0;

	/** False until an apply is granted or completes */
	bool bHasAppliedOnce = false;
};

} // namespace UE::Sequencer::SimpleView
