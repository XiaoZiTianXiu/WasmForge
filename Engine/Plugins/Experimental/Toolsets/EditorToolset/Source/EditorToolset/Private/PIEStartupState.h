// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"

namespace UE::EditorToolset
{
	// Controls polling and async completion.
	enum class EPIEStartupStatus
	{
		// Startup or warmup is pending.
		Waiting,
		// World exists; warmup elapsed. Gameplay readiness is not guaranteed.
		Ready,
		// Session ended before warmup completed.
		Ended,
		// Request deadline elapsed. The phase tells how far startup got.
		TimedOut
	};

	// How far startup has got.
	enum class EPIEStartupPhase
	{
		// No play session exists yet.
		Requested,
		// A session exists, but its start event or world is still missing.
		Starting,
		// The session started and has a world; warmup is running.
		WarmingUp
	};

	/**
	 * Tracks startup and warmup. Local single-player worlds usually exist at OnPostStarted;
	 * deferred online login postpones warmup until a world exists. Both share one deadline.
	 * Owned by FPIEStartupWatcher, which supplies editor state and monotonic time and owns callbacks/results.
	 * Explicit inputs keep timing tests independent of worlds, online services, and real-time waits.
	 */
	class FPIEStartupState
	{
	public:
		// Times are seconds; timeout covers startup, login, and warmup.
		FPIEStartupState(double InRequestTime, double InWarmupSeconds, double InTimeoutSeconds)
			: RequestTime(InRequestTime)
			, WarmupSeconds(InWarmupSeconds)
			, TimeoutSeconds(InTimeoutSeconds)
		{
		}

		// Local worlds usually exist at this event; online login may still be pending.
		void OnPostStarted()
		{
			bPostStarted = true;
		}

		// Samples session and world separately. Stop polling when the result is not Waiting.
		EPIEStartupStatus Tick(double Now, bool bHasSession, bool bHasWorld);

		// As of the last Tick.
		EPIEStartupPhase GetPhase() const
		{
			return Phase;
		}

	private:
		// Deadline origin, before the queued request runs.
		double RequestTime;
		// Settling time for the new world.
		double WarmupSeconds;
		// Caps the whole request, including stalled login.
		double TimeoutSeconds;
		// Set once both the startup event and world are observed.
		TOptional<double> WarmupStartTime;
		EPIEStartupPhase Phase = EPIEStartupPhase::Requested;
		// Distinguishes queued startup from an ended session.
		bool bPostStarted = false;
	};
}
