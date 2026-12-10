// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
* Declarations for ABTesting framework.
*/

#pragma once

#include "Containers/Array.h"
#include "Containers/BitArray.h"
#include "Containers/Queue.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Math/RandomStream.h"
#include "Misc/Build.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"

#if !UE_BUILD_SHIPPING
#define ENABLE_ABTEST 1
#else
#define ENABLE_ABTEST 0
#endif

#include "ProfilingDebugging/ScopedTimers.h"

template<typename Allocator > class TBitArray;

#if ENABLE_ABTEST
class FABTest
{
public:

	CORE_API FABTest();
	
	//returns a command to execute, if any.
	CORE_API const TCHAR* TickAndGetCommand();

	bool IsActive()
	{
		return bABTestActive;
	}

	void ReportScopeTime(double ScopeTime)
	{
		TotalScopeTimeInFrame += ScopeTime;
	}

	bool GetDoFirstScopeTest() const
	{
		return CurrentTest == 0;
	}

	static CORE_API FABTest& Get();

	static CORE_API void ABTestCmdFunc(const TArray<FString>& Args);
	static CORE_API void GPUCounterCmdFunc(const TArray<FString>& Args);

	static bool StaticIsActive()
	{
		return Get().bABTestActive;
	}

	// Invoked from the GPU profiler's end-of-pipe task when the watched GPU stat resolves.
	using FGPUSink = TFunction<void(double BusyMs)>;

	// Bound by RHI at module load (Core does not link RHI). NAME_None or an unbound Sink clears.
	DECLARE_DELEGATE_TwoParams(FSetGPUCounterDelegate, FName /*CounterName*/, FGPUSink /*Sink*/);
	static CORE_API FSetGPUCounterDelegate SetGPUCounter;

private:

	CORE_API void StartFrameLog();
	CORE_API void FrameLogTick(double Delta);

	CORE_API void Start(FString* InABTestCmds, bool bScopeTest);
	CORE_API void Stop();

	CORE_API const TCHAR* SwitchTest(int32 Index);

	FRandomStream Stream;
	bool bABTestActive;
	bool bABScopeTestActive; //whether we are doing abtesting on the scope macro rather than a CVAR.
	bool bFrameLog;
	FString ABTestCmds[2];
	int32 ABTestNumSamples;
	int32 RemainingCoolDown;
	int32 CurrentTest;
	int32 RemainingTrial;
	int32 RemainingPrint;

	int32 HistoryNum;
	int32 ReportNum;
	int32 CoolDown;
	int32 MinFramesPerTrial;
	int32 NumResamples;

	FName ActiveGPUCounter;        // NAME_None when no counter is set.
	bool bGPUCounterMode;          // The current run is reporting a GPU counter alongside frame time.
	bool bGPUCounterInstalled;     // The RHI observer is currently set; tracked so Stop can clear it.

	// One entry per completed render frame, microseconds.
	// GPU profiler enqueues at frame end, game thread drains in TickAndGetCommand.
	TQueue<uint32, EQueueMode::Mpsc> PendingGPUSamples;

	// Frame walltime samples, one per game tick.
	struct FSample
	{
		uint32 MicrosFrame;
		int32  TestIndex;
		TBitArray<> InResamples;
	};
	TArray<FSample> Samples;
	TArray<uint32> ResampleAccumulators;
	TArray<uint32> ResampleCount;
	uint32 Totals[2];
	uint32 Counts[2];

	// GPU samples, one per completed render frame. Decoupled from the frame ring because
	// render-frame rate can exceed game-tick rate (loading screens, hitches).
	struct FGPUSample
	{
		uint32 Micros;
		int32  TestIndex;
		TBitArray<> InResamples;
	};
	TArray<FGPUSample> GPUSamples;
	int32 GPUNumSamples;
	TArray<uint32> GPUResampleAccumulators;
	TArray<uint32> GPUResampleCount;
	uint32 GPUTotals[2];
	uint32 GPUCounts[2];

	double TotalTime;
	uint32 TotalFrames;
	uint32 Spikes;

	double TotalScopeTimeInFrame;
	uint64 LastGCFrame;

};

class FScopedABTimer : public FDurationTimer
{
public:
	explicit FScopedABTimer() 
		: FDurationTimer(TimerData)
		, TimerData(0)
	{
		Start();
	}

	/** Dtor, updating seconds with time delta. */
	~FScopedABTimer()
	{
		Stop();
		FABTest::Get().ReportScopeTime(Accumulator);
	}
private:
	double TimerData;
};

#define SCOPED_ABTEST() FScopedABTimer ABSCOPETIMER;
#define SCOPED_ABTEST_DOFIRSTTEST() FABTest::Get().GetDoFirstScopeTest()
#else

class FABTest
{
public:
	static bool StaticIsActive()
	{
		return false;
	}
};

#define SCOPED_ABTEST(TimerName)
#define SCOPED_ABTEST_DOFIRSTTEST() true
#endif
