// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaEvent.h"
#include "UbaLogWriter.h"
#include "UbaThread.h"

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	// Detects local filesystem stalls (network storage brownouts - on aws/ebs single ios can be held
	// for anything from 30 seconds to many minutes with the device otherwise healthy). Fully passive:
	// a watchdog thread scans the IoTrackEntry table of in-flight filesystem calls, so detection
	// costs no io of its own. One info line is logged when a stall resolves, naming the stalled call.
	// Started by call sites that detect a cloud provider (Cloud::QueryToken succeeding); runs for the
	// rest of the process lifetime.
	class IoStallDetector
	{
	public:
		~IoStallDetector() { Stop(); }

		void Start();
		void Stop();

		bool IsStalled() const { return m_currentStallStart != 0; }
		bool HasStalled() const { return m_stallCount != 0 || IsStalled(); } // Sticky - a machine that has stalled once can't be trusted for the rest of the session
		u64 GetStallCount() const { return m_stallCount; }
		u64 GetTotalStallTime() const { return m_totalStallTime; }

		static constexpr u64 StallThresholdMs = 60 * 1000; // Sub-minute stalls are business as usual on aws; only multi-minute holds are worth reacting to

	private:
		void ThreadWatchdogLoop();

		Thread m_thread;
		Event m_loopEvent;
		Atomic<bool> m_started;
		Atomic<u64> m_currentStallStart;
		Atomic<u64> m_lastStallEnd;
		Atomic<u64> m_stallCount;
		Atomic<u64> m_totalStallTime;
	};

	IoStallDetector& GetIoStallDetector();

	// For timeout log sites: once the local disk has stalled, timeouts are expected fallout for the
	// rest of the session - log them as info with a suffix explaining why instead of warning/error
	LogEntryType IoStallLogType(LogEntryType normalType);
	const tchar* IoStallLogSuffix();

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
