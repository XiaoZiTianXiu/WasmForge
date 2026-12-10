// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenEditorPerfCounter.h"
#include "HAL/PlatformTime.h"

namespace UE::AnimGen::Editor
{
	FPerfCounter::FPerfCounter()
	{
		Reset();
	}

	void FPerfCounter::Reset()
	{
		CycleIdx = 0;
		const int32 HistoryNum = History.Num();
		for (int32 HistoryIdx = 0; HistoryIdx < HistoryNum; HistoryIdx++)
		{
			History[HistoryIdx] = 0;
		}
	}
    
	void FPerfCounter::Begin()
	{
		BeginCycles = FPlatformTime::Cycles64();
	}

	void FPerfCounter::End()
	{
		History[CycleIdx % History.Num()] = FPlatformTime::Cycles64() - BeginCycles;
		CycleIdx++;
	}

	uint64 FPerfCounter::GetAverage() const
	{
		uint64 Sum = 0;

		const int32 HistoryNum = History.Num();
		for (int32 HistoryIdx = 0; HistoryIdx < HistoryNum; HistoryIdx++)
		{
			Sum += History[HistoryIdx];
		}

		return Sum / HistoryNum;
	}
}