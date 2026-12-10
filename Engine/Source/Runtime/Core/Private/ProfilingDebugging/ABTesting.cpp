// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
* Here are a number of profiling helper functions so we do not have to duplicate a lot of the glue
* code everywhere.  And we can have consistent naming for all our files.
*
*/

// Core includes.
#include "ProfilingDebugging/ABTesting.h"
#include "HAL/IConsoleManager.h"

#if ENABLE_ABTEST


#if (UE_BUILD_SHIPPING || UE_BUILD_TEST)
#define ABTEST_LOG(_FormatString_, ...) FPlatformMisc::LowLevelOutputDebugStringf(_FormatString_ TEXT("\n"), ##__VA_ARGS__)
#else
#define ABTEST_LOG(_FormatString_, ...) UE_LOG(LogConsoleResponse, Display, _FormatString_, ##__VA_ARGS__)
#endif


static TAutoConsoleVariable<int32> CVarABTestHistory(
	TEXT("abtest.HistoryNum"),
	1000,
	TEXT("Number of history frames to use for stats."));

static TAutoConsoleVariable<int32> CVarABTestReportNum(
	TEXT("abtest.ReportNum"),
	100,
	TEXT("Number of frames between reports."));

static TAutoConsoleVariable<int32> CVarABTestCoolDown(
	TEXT("abtest.CoolDown"),
	5,
	TEXT("Number of frames to discard data after each command to cover threading."));

static TAutoConsoleVariable<int32> CVarABTestMinFramesPerTrial(
	TEXT("abtest.MinFramesPerTrial"),
	10,
	TEXT("The number of frames to run a given command before switching; this is randomized."));

static TAutoConsoleVariable<int32> CVarABTestNumResamples(
	TEXT("abtest.NumResamples"),
	256,
	TEXT("The number of resamples to use to determine confidence."));


FABTest::FSetGPUCounterDelegate FABTest::SetGPUCounter;


FABTest::FABTest()
		: Stream(9567)
		, bABTestActive(false)
		, bABScopeTestActive(false)
		, bFrameLog(false)
		, ABTestNumSamples(0)
		, RemainingCoolDown(0)
		, CurrentTest(0)
		, RemainingTrial(0)
		, RemainingPrint(0)
		, HistoryNum(0)
		, ReportNum(0)
		, CoolDown(0)
		, MinFramesPerTrial(0)
		, NumResamples(0)
		, bGPUCounterMode(false)
		, bGPUCounterInstalled(false)
		, GPUNumSamples(0)
		, TotalScopeTimeInFrame(0)
		, LastGCFrame(0)
	{
		Totals[0] = Totals[1] = 0;
		Counts[0] = Counts[1] = 0;
		GPUTotals[0] = GPUTotals[1] = 0;
		GPUCounts[0] = GPUCounts[1] = 0;
	}

void FABTest::StartFrameLog()
{
	TotalTime = 0.0;
	TotalFrames = 0;
	Spikes = 0;
	bFrameLog = true;
	ABTEST_LOG(TEXT("Starting frame log."));
}

void FABTest::FrameLogTick(double Delta)
{
	if (Delta > .034)
	{
		Spikes++;
	}
	else
	{
		TotalFrames++;
		TotalTime += Delta;
	}
	if (TotalFrames > 0 && TotalFrames % 1000 == 0)
	{
		ABTEST_LOG(TEXT("%8d frames   %6.3fms/f    %8d spikes rejected "), TotalFrames, float(1000.0 * TotalTime / TotalFrames), Spikes);
	}
}

// Bootstrap confidence for one metric. Returns absolute diff in ms, which arm wins, and noise%.
static void ComputeConfidence(
	uint32 TotalA, uint32 CountA,
	uint32 TotalB, uint32 CountB,
	const TArray<uint32>& ResampleAcc, const TArray<uint32>& ResampleCnt,
	int32 NumResamples,
	float& OutMeanAMs, float& OutMeanBMs,
	float& OutDiffMs, bool& bOutAIsFaster, float& OutNoisePercent)
{
	OutMeanAMs = float(TotalA) / float(CountA) / 1000.0f;
	OutMeanBMs = float(TotalB) / float(CountB) / 1000.0f;
	OutDiffMs = OutMeanAMs - OutMeanBMs;
	bOutAIsFaster = false;
	if (OutDiffMs < 0.0f)
	{
		OutDiffMs = -OutDiffMs;
		bOutAIsFaster = true;
	}

	TArray<float> Scores;
	Scores.Reserve(NumResamples);

	const uint32 TotalSum = TotalA + TotalB;
	const uint32 TotalCnt = CountA + CountB;
	for (int32 i = 0; i < NumResamples; i++)
	{
		const uint32 Cnt = ResampleCnt[i];
		if (Cnt == 0 || Cnt >= TotalCnt)
		{
			continue;
		}
		const uint32 OppositeSum = TotalSum - ResampleAcc[i];
		const uint32 OppositeCnt = TotalCnt - Cnt;
		// FMath::Abs makes the bootstrap one-sided (could equivalently have used the inverse
		// permutation), so the 90% confidence interval is at score index 80/100 etc.
		const float Sample = FMath::Abs(
			(float(ResampleAcc[i]) / float(Cnt) / 1000.0f) -
			(float(OppositeSum) / float(OppositeCnt) / 1000.0f));
		Scores.Add(Sample);
	}
	Scores.Sort();
	int32 Conf = Scores.Num();
	for (int32 Trial = 0; Trial < Scores.Num(); Trial++)
	{
		if (Scores[Trial] > OutDiffMs)
		{
			Conf = Trial;
			break;
		}
	}
	OutNoisePercent = (1.0f - (0.5f + float(Conf) / float(NumResamples) / 2.0f)) * 100.0f;
}

const TCHAR* FABTest::TickAndGetCommand()
{
	const TCHAR* OutCommand = nullptr;

	static double LastTime = 0;
	if (bABTestActive && RemainingCoolDown)
	{
		RemainingCoolDown--;
		// GPU samples produced during cooldown belong to neither arm cleanly.
		uint32 Discard;
		while (PendingGPUSamples.Dequeue(Discard)) {}
	}
	else if (bABTestActive && LastGCFrame != GLastGCFrame && !bABScopeTestActive) // reject GC frames for whole game tests
	{
		ABTEST_LOG(TEXT("Rejecting abtest frame because of GC."));
		// Drop pending GPU samples for the same reason we reject the frame.
		uint32 Discard;
		while (PendingGPUSamples.Dequeue(Discard)) {}
	}
	else if (bABTestActive)
	{
		double Delta;
		if (bABScopeTestActive)
		{
			Delta = TotalScopeTimeInFrame;
		}
		else
		{
			Delta = FPlatformTime::Seconds() - LastTime;
			check(Delta > 0.0);
		}

		FSample* Sample = nullptr;
		if (ABTestNumSamples < HistoryNum)
		{
			check(ABTestNumSamples == Samples.Num());
			Sample = &Samples.AddDefaulted_GetRef();
		}
		else
		{
			Sample = &Samples[ABTestNumSamples % HistoryNum];

			// remove the old frame data
			check(Totals[Sample->TestIndex] > Sample->MicrosFrame || bABScopeTestActive);
			Totals[Sample->TestIndex] -= Sample->MicrosFrame;
			check(Counts[Sample->TestIndex]);
			Counts[Sample->TestIndex]--;
			check(Sample->InResamples.Num() == NumResamples);
			for (TConstSetBitIterator<> CurIndexIt(Sample->InResamples); CurIndexIt; ++CurIndexIt)
			{
				int32 ResampleIndex = CurIndexIt.GetIndex();
				check(ResampleAccumulators[ResampleIndex] > Sample->MicrosFrame || bABScopeTestActive);
				ResampleAccumulators[ResampleIndex] -= Sample->MicrosFrame;
				check(ResampleCount[ResampleIndex]);
				ResampleCount[ResampleIndex]--;
			}
		}
		ABTestNumSamples++;
		Sample->MicrosFrame = uint32(Delta * 1000000.0f);
		check(Sample->MicrosFrame || bABScopeTestActive);
		Sample->TestIndex = CurrentTest;
		Totals[Sample->TestIndex] += Sample->MicrosFrame;
		Counts[Sample->TestIndex]++;
		Sample->InResamples.Empty(NumResamples);
		for (int32 ResampleIndex = 0; ResampleIndex < NumResamples; ResampleIndex++)
		{
			bool In = Stream.FRand() > 0.5f;
			Sample->InResamples.Add(In);
			if (In)
			{
				ResampleAccumulators[ResampleIndex] += Sample->MicrosFrame;
				ResampleCount[ResampleIndex]++;
			}
		}

		// One bootstrap sample per dequeued entry.
		if (bGPUCounterMode)
		{
			uint32 GPUMicros;
			while (PendingGPUSamples.Dequeue(GPUMicros))
			{
				FGPUSample* GPUSample = nullptr;
				if (GPUNumSamples < HistoryNum)
				{
					check(GPUNumSamples == GPUSamples.Num());
					GPUSample = &GPUSamples.AddDefaulted_GetRef();
				}
				else
				{
					GPUSample = &GPUSamples[GPUNumSamples % HistoryNum];

					check(GPUTotals[GPUSample->TestIndex] >= GPUSample->Micros);
					GPUTotals[GPUSample->TestIndex] -= GPUSample->Micros;
					check(GPUCounts[GPUSample->TestIndex]);
					GPUCounts[GPUSample->TestIndex]--;
					check(GPUSample->InResamples.Num() == NumResamples);
					for (TConstSetBitIterator<> CurIndexIt(GPUSample->InResamples); CurIndexIt; ++CurIndexIt)
					{
						const int32 ResampleIndex = CurIndexIt.GetIndex();
						check(GPUResampleAccumulators[ResampleIndex] >= GPUSample->Micros);
						GPUResampleAccumulators[ResampleIndex] -= GPUSample->Micros;
						check(GPUResampleCount[ResampleIndex]);
						GPUResampleCount[ResampleIndex]--;
					}
				}
				GPUNumSamples++;
				GPUSample->Micros = GPUMicros;
				GPUSample->TestIndex = CurrentTest;
				GPUTotals[GPUSample->TestIndex] += GPUMicros;
				GPUCounts[GPUSample->TestIndex]++;
				GPUSample->InResamples.Empty(NumResamples);
				for (int32 ResampleIndex = 0; ResampleIndex < NumResamples; ResampleIndex++)
				{
					bool In = Stream.FRand() > 0.5f;
					GPUSample->InResamples.Add(In);
					if (In)
					{
						GPUResampleAccumulators[ResampleIndex] += GPUMicros;
						GPUResampleCount[ResampleIndex]++;
					}
				}
			}
		}

		check(RemainingPrint);
		if (!--RemainingPrint)
		{
			if (bGPUCounterMode)
			{
				const TCHAR* GPUPrefix   = TEXT("[abtest][GPU  ] ");
				const TCHAR* FramePrefix = TEXT("[abtest][frame] ");

				if (GPUCounts[0] && GPUCounts[1])
				{
					float MeanA, MeanB, Diff, Noise;
					bool bAFaster;
					ComputeConfidence(
						GPUTotals[0], GPUCounts[0], GPUTotals[1], GPUCounts[1],
						GPUResampleAccumulators, GPUResampleCount, NumResamples,
						MeanA, MeanB, Diff, bAFaster, Noise);

					ABTEST_LOG(TEXT("%s'%s' GPU counter:"), GPUPrefix, *ActiveGPUCounter.ToString());
					ABTEST_LOG(TEXT("%s      %7.4fms  (%4d samples)  A = '%s'"), GPUPrefix, MeanA, GPUCounts[0], *ABTestCmds[0]);
					ABTEST_LOG(TEXT("%s      %7.4fms  (%4d samples)  B = '%s'"), GPUPrefix, MeanB, GPUCounts[1], *ABTestCmds[1]);
					if (bAFaster)
					{
						ABTEST_LOG(TEXT("%s      A is %7.4fms faster than B;  %3.0f%% chance this is noise."), GPUPrefix, Diff, Noise);
					}
					else
					{
						ABTEST_LOG(TEXT("%s      B is %7.4fms faster than A;  %3.0f%% chance this is noise."), GPUPrefix, Diff, Noise);
					}
				}
				else
				{
					ABTEST_LOG(TEXT("%sNo GPU samples yet for '%s' (the pass may not have run, or both arms have not been sampled)."), GPUPrefix, *ActiveGPUCounter.ToString());
				}

				if (Counts[0] && Counts[1])
				{
					float MeanA, MeanB, Diff, Noise;
					bool bAFaster;
					ComputeConfidence(
						Totals[0], Counts[0], Totals[1], Counts[1],
						ResampleAccumulators, ResampleCount, NumResamples,
						MeanA, MeanB, Diff, bAFaster, Noise);

					ABTEST_LOG(TEXT("%sframe time:"), FramePrefix);
					ABTEST_LOG(TEXT("%s     %7.4fms  (%4d samples)  A"), FramePrefix, MeanA, Counts[0]);
					ABTEST_LOG(TEXT("%s     %7.4fms  (%4d samples)  B"), FramePrefix, MeanB, Counts[1]);
					if (bAFaster)
					{
						ABTEST_LOG(TEXT("%s      A is %7.4fms faster than B;  %3.0f%% chance this is noise."), FramePrefix, Diff, Noise);
					}
					else
					{
						ABTEST_LOG(TEXT("%s      B is %7.4fms faster than A;  %3.0f%% chance this is noise."), FramePrefix, Diff, Noise);
					}
				}
				else
				{
					ABTEST_LOG(TEXT("%sNo frame samples?"), FramePrefix);
				}

				ABTEST_LOG(TEXT("----------------"));
			}
			else
			{
				// Log scrapers depend on the byte layout below. Don't reformat.
				if (Counts[0] && Counts[1])
				{
					float MeanA, MeanB, Diff, Noise;
					bool bAFaster;
					ComputeConfidence(
						Totals[0], Counts[0], Totals[1], Counts[1],
						ResampleAccumulators, ResampleCount, NumResamples,
						MeanA, MeanB, Diff, bAFaster, Noise);

					ABTEST_LOG(TEXT("      %7.4fms  (%4d samples)  A = '%s'"), MeanA, Counts[0], *ABTestCmds[0]);
					ABTEST_LOG(TEXT("      %7.4fms  (%4d samples)  B = '%s'"), MeanB, Counts[1], *ABTestCmds[1]);
					if (bAFaster)
					{
						ABTEST_LOG(TEXT("      A is %7.4fms faster than B;  %3.0f%% chance this is noise."), Diff, Noise);
					}
					else
					{
						ABTEST_LOG(TEXT("      B is %7.4fms faster than A;  %3.0f%% chance this is noise."), Diff, Noise);
					}

					ABTEST_LOG(TEXT("----------------"));
				}
				else
				{
					ABTEST_LOG(TEXT("No Samples?"));
				}
			}
			RemainingPrint = ReportNum;
		}
		check(RemainingTrial);
		if (!--RemainingTrial)
		{
			OutCommand = SwitchTest(1 - CurrentTest);
		}
	}
	else if (bFrameLog)
	{
		FrameLogTick(FPlatformTime::Seconds() - LastTime);
	}
	LastTime = FPlatformTime::Seconds();

	TotalScopeTimeInFrame = 0.0;
	LastGCFrame = GLastGCFrame;
	return OutCommand;
}

FABTest& FABTest::Get()
{
	static FABTest Singleton;
	return Singleton;
}

void FABTest::ABTestCmdFunc(const TArray<FString>& Args)
{
	FString ABTestCmds[2];
	if (Args.Num() == 1 && Args[0].Compare(FString("framelog"), ESearchCase::IgnoreCase) == 0)
	{
		Get().Stop();
		Get().StartFrameLog();
		return;
	}
	if (Args.Num() == 1 && Args[0].Compare(FString("stop"), ESearchCase::IgnoreCase) == 0)
	{
		Get().Stop();		
		return;
	}
	if (Args.Num() == 1 && Args[0].Compare(FString("scope"), ESearchCase::IgnoreCase) == 0)
	{
		ABTestCmds[0] = FString("ScopeA");
		ABTestCmds[1] = FString("ScopeB");
		Get().Start(ABTestCmds, true);
		return;
	}
	if (Args.Num() == 3 && !Args[0].StartsWith(TEXT("\"")))
	{
		ABTestCmds[0] = Args[0].TrimQuotes() + TEXT(" ") + Args[1].TrimQuotes();
		ABTestCmds[1] = Args[0].TrimQuotes() + TEXT(" ") + Args[2].TrimQuotes();
	}
	else if (Args.Num() > 2 && Args[0].StartsWith(TEXT("\"")))
	{
		FString Work;
		int32 Test = 0;
		for (int32 Index = 0; Index < Args.Num(); Index++)
		{
			Work += Args[Index];
			if (Work.Len() > 2 && Work.StartsWith(TEXT("\"")) && Work.EndsWith(TEXT("\"")))
			{
				ABTestCmds[Test++] = Work.TrimQuotes();
				Work.Empty();
				if (Test > 1)
				{
					break;
				}
			}
			else if (Index + 1 < Args.Num())
			{
				Work += TEXT(" ");
			}
		}
	}
	else if (Args.Num() == 2)
	{
		ABTestCmds[0] = Args[0].TrimQuotes();
		ABTestCmds[1] = Args[1].TrimQuotes();
	}
	else
	{
		ABTEST_LOG(TEXT("abtest command requires two (quoted) arguments or three args or 'stop' or 'scope'."));
		ABTEST_LOG(TEXT("Example: abtest \"r.MyCVar 0\" \"r.MyCVar 1\""));
		ABTEST_LOG(TEXT("Example: abtest r.MyCVar 0 1"));
		ABTEST_LOG(TEXT("Optionally precede with `abtest.GPUCounter <stat-name>` to also report that named GPU stat's per-frame time alongside whole-frame walltime."));
		return;
	}
	Get().Start(ABTestCmds, false);
}

void FABTest::GPUCounterCmdFunc(const TArray<FString>& Args)
{
	FABTest& T = Get();

	if (T.bABTestActive)
	{
		ABTEST_LOG(TEXT("Stop the active abtest before setting a GPU counter (`abtest stop` first)."));
		return;
	}

	const bool bClear =
		Args.Num() == 0 ||
		(Args.Num() == 1 && (
			Args[0].Compare(FString("off"),  ESearchCase::IgnoreCase) == 0 ||
			Args[0].Compare(FString("none"), ESearchCase::IgnoreCase) == 0 ||
			Args[0].IsEmpty()));

	if (bClear)
	{
		const bool bWasSet = !T.ActiveGPUCounter.IsNone();
		T.ActiveGPUCounter = NAME_None;
		if (bWasSet)
		{
			ABTEST_LOG(TEXT("GPU counter cleared."));
		}
		else
		{
			ABTEST_LOG(TEXT("No GPU counter was set."));
		}
		return;
	}

	if (Args.Num() != 1)
	{
		ABTEST_LOG(TEXT("abtest.GPUCounter requires one argument: the GPU stat display or stat name (e.g. 'TAA', 'BasePass'), or 'off'/'none' to clear."));
		return;
	}

	T.ActiveGPUCounter = FName(*Args[0]);
	ABTEST_LOG(TEXT("Set GPU counter to '%s'. Run `abtest \"<cvar A>\" \"<cvar B>\"` to start a dual-reported A/B test. (If the name is wrong or the pass has not run, the report will show 'No GPU samples yet'.)"), *T.ActiveGPUCounter.ToString());
}

void FABTest::Stop()
{
	if (bABTestActive)
	{
		ABTEST_LOG(TEXT("Running 'A' console command and stopping test."));
		SwitchTest(0);
		bABTestActive = false;
		if (bGPUCounterInstalled)
		{
			SetGPUCounter.ExecuteIfBound(NAME_None, FGPUSink());
			bGPUCounterInstalled = false;
		}
		bGPUCounterMode = false;
		uint32 Discard;
		while (PendingGPUSamples.Dequeue(Discard)) {}
	}
	else if (bFrameLog)
	{
		ABTEST_LOG(TEXT("Stopping frame log."));
		bFrameLog = false;
	}
	bABScopeTestActive = false;
}

void FABTest::Start(FString* InABTestCmds, bool bScopeTest)
{
	if (bABTestActive)
	{
		Stop();
	}

	if (InABTestCmds)
	{
		ABTestCmds[0] = InABTestCmds[0];
		ABTestCmds[1] = InABTestCmds[1];
	}
	else
	{
		ABTestCmds[0] = FString();
		ABTestCmds[1] = FString();
	}

	bABScopeTestActive = bScopeTest;

	HistoryNum = CVarABTestHistory.GetValueOnGameThread();
	ReportNum = CVarABTestReportNum.GetValueOnGameThread();
	CoolDown = CVarABTestCoolDown.GetValueOnGameThread();
	MinFramesPerTrial = CVarABTestMinFramesPerTrial.GetValueOnGameThread();
	NumResamples = CVarABTestNumResamples.GetValueOnGameThread();

	Samples.Empty(HistoryNum);
	ResampleAccumulators.Empty(NumResamples);
	ResampleAccumulators.AddZeroed(NumResamples);
	ResampleCount.Empty(NumResamples);
	ResampleCount.AddZeroed(NumResamples);
	GPUSamples.Empty(HistoryNum);
	GPUResampleAccumulators.Empty(NumResamples);
	GPUResampleAccumulators.AddZeroed(NumResamples);
	GPUResampleCount.Empty(NumResamples);
	GPUResampleCount.AddZeroed(NumResamples);
	ABTestNumSamples = 0;
	GPUNumSamples = 0;
	Totals[0] = 0;
	Totals[1] = 0;
	Counts[0] = 0;
	Counts[1] = 0;
	GPUTotals[0] = GPUTotals[1] = 0;
	GPUCounts[0] = GPUCounts[1] = 0;
	RemainingPrint = ReportNum;
	{
		uint32 Discard;
		while (PendingGPUSamples.Dequeue(Discard)) {}
	}

	// Scope-test wins over counter mode — the two are mutually exclusive.
	if (bScopeTest && !ActiveGPUCounter.IsNone())
	{
		ABTEST_LOG(TEXT("Ignoring GPU counter '%s' for this scope test (mutually exclusive)."), *ActiveGPUCounter.ToString());
		bGPUCounterMode = false;
	}
	else if (!ActiveGPUCounter.IsNone() && SetGPUCounter.IsBound())
	{
		// Called once per render frame with busy time summed across queues/GPUs.
		FGPUSink Sink = [](double BusyMs)
		{
			const double Clamped = FMath::Min(FMath::Max(0.0, BusyMs) * 1000.0, double(TNumericLimits<uint32>::Max()));
			const uint32 Micros = uint32(Clamped);
			if (Micros > 0)
			{
				FABTest::Get().PendingGPUSamples.Enqueue(Micros);
			}
		};
		SetGPUCounter.Execute(ActiveGPUCounter, MoveTemp(Sink));
		bGPUCounterMode = true;
		bGPUCounterInstalled = true;
	}
	else
	{
		bGPUCounterMode = false;
		if (!ActiveGPUCounter.IsNone() && !SetGPUCounter.IsBound())
		{
			ABTEST_LOG(TEXT("GPU counter '%s' set but RHI hook is not bound — running frame-time-only."), *ActiveGPUCounter.ToString());
		}
	}

	bABTestActive = true;
	SwitchTest(0);
	if (bGPUCounterMode)
	{
		ABTEST_LOG(TEXT("abtest started with GPU counter '%s', A = '%s' and B = '%s'"), *ActiveGPUCounter.ToString(), *ABTestCmds[0], *ABTestCmds[1]);
	}
	else
	{
		ABTEST_LOG(TEXT("abtest started with A = '%s' and B = '%s'"), *ABTestCmds[0], *ABTestCmds[1]);
	}
}

const TCHAR* FABTest::SwitchTest(int32 Index)
{
	RemainingCoolDown = CoolDown;
	CurrentTest = Index;
	RemainingTrial = Stream.RandRange(MinFramesPerTrial, MinFramesPerTrial * 3);
	check(RemainingTrial);

	if (!bABScopeTestActive)
	{
		return *(ABTestCmds[CurrentTest]);
	}
	return nullptr;
}

static FAutoConsoleCommand ABTestCmd(
	TEXT("abtest"),
	TEXT("Provide two console commands or 'stop' to stop the abtest. Frames are timed with the two options, logging results over time. Optionally precede with `abtest.GPUCounter <stat-name>` to scope the comparison to a named GPU pass while also reporting whole-frame time."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&FABTest::ABTestCmdFunc)
	);

static FAutoConsoleCommand ABTestGPUCounterCmd(
	TEXT("abtest.GPUCounter"),
	TEXT("Sets a named GPU stat (as shown in `stat GPU`) for the next `abtest` run. When set, the abtest report includes per-arm GPU timing for that pass alongside whole-frame time. The reported value is the stat's busy time summed across all queues and GPUs (graphics + async-compute portions). Pass 'off' or 'none' (or no args) to clear. Must be issued before `abtest` starts. Pass-specific stats only appear after their module's first render."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&FABTest::GPUCounterCmdFunc)
	);

#endif

