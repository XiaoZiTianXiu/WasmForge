// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaIoStallDetector.h"
#include "UbaLogger.h"
#include "UbaTimer.h"

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	IoStallDetector& GetIoStallDetector()
	{
		static IoStallDetector detector;
		return detector;
	}

	void IoStallDetector::Start()
	{
		bool expected = false;
		if (!m_started.compare_exchange_strong(expected, true))
			return;
		m_loopEvent.Create(EventResetType_Manual);
		m_thread.Start([this]() { ThreadWatchdogLoop(); return 0; }, TC("UbaIoWatch"));
	}

	void IoStallDetector::Stop()
	{
		if (!m_started)
			return;
		m_loopEvent.Set();
		m_thread.Wait();
		m_loopEvent.Destroy();
		m_currentStallStart = 0;
		m_started = false;
	}

	void IoStallDetector::ThreadWatchdogLoop()
	{
		u64 stallStart = 0;
		StringBuffer<512> stallDesc;

		while (!m_loopEvent.IsSet(5000))
		{
			u64 now = GetTime();
			StringBuffer<512> desc;
			u64 oldest = IoTrackGetOldest(desc);

			bool stalled = oldest && TimeToMs(now - oldest) >= StallThresholdMs;
			if (stalled)
			{
				if (!stallStart || oldest < stallStart)
					stallStart = oldest;
				if (desc.count)
					stallDesc.Clear().Append(desc);
				m_currentStallStart = stallStart;
			}
			else if (stallStart)
			{
				u64 duration = now - stallStart;
				++m_stallCount;
				m_totalStallTime += duration;
				m_lastStallEnd = now;
				m_currentStallStart = 0;
				LoggerWithWriter logger(g_consoleLogWriter);
				logger.Info(TC("Local disk stall detected: %s stuck for %s. Timeout warnings are logged as info for the rest of the session"), stallDesc.count ? stallDesc.data : TC("<unknown io>"), TimeToText(duration).str);
				stallStart = 0;
				stallDesc.Clear();
			}
		}
	}

	LogEntryType IoStallLogType(LogEntryType normalType)
	{
		return GetIoStallDetector().HasStalled() ? LogEntryType_Info : normalType;
	}

	const tchar* IoStallLogSuffix()
	{
		return GetIoStallDetector().HasStalled() ? TC(" (local disk stalls have been detected on this machine)") : TC("");
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
