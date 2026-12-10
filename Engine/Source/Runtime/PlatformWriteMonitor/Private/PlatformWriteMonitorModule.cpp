// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlatformWriteMonitorModule.h"
#include "PlatformWriteMonitorProvider.h"
#include "Features/IModularFeatures.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/ThreadSafeBool.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Stats/Stats.h"
#include "ProfilingDebugging/CsvProfiler.h"

DECLARE_STATS_GROUP(TEXT("PlatformWriteMonitor"), STATGROUP_PlatformWriteMonitor, STATCAT_Advanced);
DECLARE_DWORD_COUNTER_STAT(TEXT("Bytes Written (MiB)"),          STAT_DiskWriteBytesWrittenMiB,    STATGROUP_PlatformWriteMonitor);
DECLARE_DWORD_COUNTER_STAT(TEXT("Budget Remaining (MiB)"),       STAT_DiskWriteBudgetRemainingMiB, STATGROUP_PlatformWriteMonitor);
DECLARE_DWORD_COUNTER_STAT(TEXT("Ops Count"),                    STAT_DiskWriteOpsCount,           STATGROUP_PlatformWriteMonitor);
DECLARE_DWORD_COUNTER_STAT(TEXT("Ops Remaining"),                STAT_DiskWriteOpsRemaining,       STATGROUP_PlatformWriteMonitor);

CSV_DEFINE_CATEGORY(PlatformWriteMonitor, true);
CSV_DEFINE_STAT(PlatformWriteMonitor, BytesWrittenMiB);
CSV_DEFINE_STAT(PlatformWriteMonitor, BudgetRemainingMiB);
CSV_DEFINE_STAT(PlatformWriteMonitor, OpsCount);
CSV_DEFINE_STAT(PlatformWriteMonitor, OpsRemaining);

bool GPlatformWriteMonitorCollectStats = true;
static FAutoConsoleVariableRef CVarPlatformWriteMonitorCollectStats(
	TEXT("PlatformWrite.CollectStats"),
	GPlatformWriteMonitorCollectStats,
	TEXT("Enables automatic collection of CSV and performance stats for disk write monitoring."));


class FPlatformWriteMonitorModule : public IPlatformWriteMonitorModule
{
public:
	virtual void StartupModule() override
	{
		EndFrameHandle = FCoreDelegates::OnEndFrame.AddRaw(this, &FPlatformWriteMonitorModule::OnEndFrame);
#if !UE_BUILD_SHIPPING
		OnScreenMessagesHandle = FCoreDelegates::OnGetOnScreenMessages.AddRaw(this, &FPlatformWriteMonitorModule::OnGetOnScreenMessages);
#endif // !UE_BUILD_SHIPPING
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);

#if !UE_BUILD_SHIPPING
		FCoreDelegates::OnGetOnScreenMessages.Remove(OnScreenMessagesHandle);
#endif // !UE_BUILD_SHIPPING
	}

	virtual IPlatformWriteMonitorProvider* GetProvider() const override
	{
		if (IModularFeatures::Get().IsModularFeatureAvailable(IPlatformWriteMonitorProvider::GetModularFeatureName()))
		{
			return &IModularFeatures::Get().GetModularFeature<IPlatformWriteMonitorProvider>(IPlatformWriteMonitorProvider::GetModularFeatureName());
		}
		return nullptr;
	}

	virtual const FPlatformWriteInfo& GetLatestWriteInfo() const override
	{
		return CachedStats;
	}

private:
	void OnEndFrame()
	{
		if (IPlatformWriteMonitorProvider* Provider = GetProvider())
		{
			CachedStats = Provider->GetLatestWriteInfo();

			if (GPlatformWriteMonitorCollectStats)
			{
				if (CachedStats.ByteLimit > 0)
				{
					const uint32 BudgetRemainingMiB = (uint32)(CachedStats.BytesRemaining / (1024 * 1024));
					const uint32 BytesWrittenMiB    = (uint32)(FMath::Max<int64>(0, (int64)CachedStats.ByteLimit - (int64)CachedStats.BytesRemaining) / (1024 * 1024));

					SET_DWORD_STAT(STAT_DiskWriteBytesWrittenMiB,    BytesWrittenMiB);
					SET_DWORD_STAT(STAT_DiskWriteBudgetRemainingMiB, BudgetRemainingMiB);

					CSV_CUSTOM_STAT_DEFINED(BytesWrittenMiB,    (int32)BytesWrittenMiB,    ECsvCustomStatOp::Set);
					CSV_CUSTOM_STAT_DEFINED(BudgetRemainingMiB, (int32)BudgetRemainingMiB, ECsvCustomStatOp::Set);
				}

				if (CachedStats.OpsLimit > 0)
				{
					const uint32 OpsCount = CachedStats.OpsLimit - FMath::Min(CachedStats.OpsRemaining, CachedStats.OpsLimit);

					SET_DWORD_STAT(STAT_DiskWriteOpsCount,     OpsCount);
					SET_DWORD_STAT(STAT_DiskWriteOpsRemaining, CachedStats.OpsRemaining);

					CSV_CUSTOM_STAT_DEFINED(OpsCount,     (int32)OpsCount,                  ECsvCustomStatOp::Set);
					CSV_CUSTOM_STAT_DEFINED(OpsRemaining, (int32)CachedStats.OpsRemaining,  ECsvCustomStatOp::Set);
				}
			}
		}
	}


	FDelegateHandle EndFrameHandle;
	FPlatformWriteInfo CachedStats;

#if !UE_BUILD_SHIPPING
public:
	void ToggleInfoDisplay();
	void StartDebugTest(int32 NumWrites, float MiBPerWrite, float SecondsPerWrite);

private:
	void OnGetOnScreenMessages(FCoreDelegates::FSeverityMessageMap& OutMessages);

	FDelegateHandle OnScreenMessagesHandle;
	FThreadSafeBool bTestRunning{false};
	bool            bShowInfoLines{false};
#endif // !UE_BUILD_SHIPPING
};










#if !UE_BUILD_SHIPPING

static FAutoConsoleCommand CmdDebugShow(
	TEXT("PlatformWrite.DebugShow"),
	TEXT("Toggle on-screen disk write stats."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FPlatformWriteMonitorModule* Module = FModuleManager::LoadModulePtr<FPlatformWriteMonitorModule>("PlatformWriteMonitor");
		if (Module)
		{
			Module->ToggleInfoDisplay();
		}
	})
);

static FAutoConsoleCommand CmdDebugTest(
	TEXT("PlatformWrite.DebugTest"),
	TEXT("[NumWrites=10] [MiBPerWrite=0.5] [SecondsPerWrite=2.0] Write test data to exercise disk write stats."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FPlatformWriteMonitorModule* Module = FModuleManager::LoadModulePtr<FPlatformWriteMonitorModule>("PlatformWriteMonitor");
		if (Module)
		{
			const int32 NumWrites       = Args.Num() > 0 ? FMath::Max(1, FCString::Atoi(*Args[0])) : 10;
			const float MiBPerWrite     = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.5f;
			const float SecondsPerWrite = Args.Num() > 2 ? FMath::Max(0.0f, FCString::Atof(*Args[2])) : 2.0f;
			Module->StartDebugTest(NumWrites, MiBPerWrite, SecondsPerWrite);
		}
	})
);

static FAutoConsoleCommand CmdDebugExhaustTest(
	TEXT("PlatformWrite.DebugExhaustTest"),
	TEXT("[WindowSeconds=<platform window>] Run a write test to exhaust the platform's byte limit."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FPlatformWriteMonitorModule* Module = FModuleManager::LoadModulePtr<FPlatformWriteMonitorModule>("PlatformWriteMonitor");
		if (Module)
		{
			const FPlatformWriteInfo& Stats = Module->GetLatestWriteInfo();
			if (Stats.ByteLimit > 0)
			{
				const float PlatformWindowS = Stats.WindowMS / 1000.0f;
				const float TestWindowS     = Args.Num() > 0 ? FMath::Max(1.0f, FCString::Atof(*Args[0])) : PlatformWindowS;
				const float WindowScale     = TestWindowS / PlatformWindowS;
				const float ByteLimitMiB = Stats.ByteLimit / (1024.0f * 1024.0f);
				const float RemainingMiB = Stats.BytesRemaining / (1024.0f * 1024.0f);

				if (Stats.OpsLimit > 0)
				{
					// ops-constrained: compress ops into the test window but write only the remaining budget
					const int32 NumWrites       = FMath::Max(1, (int32)(Stats.OpsLimit * WindowScale));
					const float SecondsPerWrite = TestWindowS / NumWrites;
					const float MiBPerWrite     = RemainingMiB / NumWrites;
					Module->StartDebugTest(NumWrites, MiBPerWrite, SecondsPerWrite);
				}
				else
				{
					// bytes-only: spread the remaining budget across the test window; StartDebugTest caps individual writes and scales NumWrites accordingly
					const float SecondsPerWrite = 2.0f;
					const int32 NumWrites       = FMath::Max(1, (int32)(TestWindowS / SecondsPerWrite));
					const float MiBPerWrite     = RemainingMiB / NumWrites;
					Module->StartDebugTest(NumWrites, MiBPerWrite, SecondsPerWrite);
				}
			}
		}
	})
);

// this can be used to confirm the advised rate is correct. As long as nothing else is writing, the advised rate should remain unchanged while the test is running.
static FAutoConsoleCommand CmdDebugAdvisedTest(
	TEXT("PlatformWrite.DebugAdvisedTest"),
	TEXT("[Seconds=30] Write at the current advised rate for the given duration."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FPlatformWriteMonitorModule* Module = FModuleManager::LoadModulePtr<FPlatformWriteMonitorModule>("PlatformWriteMonitor");
		if (Module)
		{
			const FPlatformWriteInfo& Stats = Module->GetLatestWriteInfo();
			if (Stats.ByteLimit > 0 && Stats.AdvisedWriteRate > 0 && Stats.AdvisedWriteRate != MAX_uint64)
			{
				const float DurationS      = Args.Num() > 0 ? FMath::Max(1.0f, FCString::Atof(*Args[0])) : 30.0f;
				const float AdvisedMiBPerS = Stats.AdvisedWriteRate / (1024.0f * 1024.0f);

				if (Stats.AdvisedOpsRate > 0 && Stats.AdvisedOpsRate != MAX_uint32)
				{
					// ops-constrained: space writes at the advised op rate
					const int32 NumWrites       = FMath::Max(1, (int32)(DurationS * Stats.AdvisedOpsRate / 60.0f));
					const float SecondsPerWrite = DurationS / NumWrites;
					const float MiBPerWrite     = AdvisedMiBPerS * SecondsPerWrite;
					Module->StartDebugTest(NumWrites, MiBPerWrite, SecondsPerWrite);
				}
				else
				{
					// bytes-only: write at the advised rate once per interval
					const float SecondsPerWrite = 2.0f;
					const int32 NumWrites       = FMath::Max(1, (int32)(DurationS / SecondsPerWrite));
					const float MiBPerWrite     = AdvisedMiBPerS * SecondsPerWrite;
					Module->StartDebugTest(NumWrites, MiBPerWrite, SecondsPerWrite);
				}
			}
		}
	})
);

void FPlatformWriteMonitorModule::ToggleInfoDisplay()
{
	bShowInfoLines = !bShowInfoLines;
}


void FPlatformWriteMonitorModule::StartDebugTest(int32 NumWrites, float MiBPerWrite, float SecondsPerWrite)
{
	if (bTestRunning)
	{
		UE_LOG(LogTemp, Warning, TEXT("DiskWriteTest: a test is already running"));
		return;
	}

	struct FTestState
	{
		int32         WritesRemaining;
		float         TimeSinceLastWrite;
		float         SecondsPerWrite;
		int64                        BytesPerWrite;
		TArray<uint8> Buffer;
		FString       Path;
		TUniquePtr<IFileHandle>      Handle;
		FThreadSafeBool              bWriteInProgress{false};
	};

	// sanitize the parameters so the write size doesn't go over our reasonable buffer size
	constexpr float MaxMiBPerWrite = 128.0f;
	const float ActualMiBPerWrite  = FMath::Min(FMath::Max(0.0f, MiBPerWrite), MaxMiBPerWrite);
	const float WriteScale         = ActualMiBPerWrite > 0.0f ? FMath::Max(1.0f, MiBPerWrite / ActualMiBPerWrite) : 1.0f;
	const int64 BytesPerWrite      = FMath::Max(1LL, (int64)(ActualMiBPerWrite * 1024 * 1024));


	TSharedPtr<FTestState> State = MakeShared<FTestState>();
	State->WritesRemaining    = FMath::Max(1, (int32)(NumWrites * WriteScale));
	State->SecondsPerWrite    = SecondsPerWrite / WriteScale;
	State->TimeSinceLastWrite = State->SecondsPerWrite; // this ensures first write fires immediately
	State->BytesPerWrite      = BytesPerWrite;
	State->Buffer.SetNumZeroed(BytesPerWrite);
	const FString SaveDir = FPaths::HasProjectPersistentDownloadDir() ? FPaths::ProjectPersistentDownloadDir() : FPaths::ProjectSavedDir();
	State->Path = SaveDir / TEXT("DiskMonTest.tmp");
	State->Handle = TUniquePtr<IFileHandle>(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*State->Path));
	if (!State->Handle)
	{
		UE_LOG(LogTemp, Warning, TEXT("DiskWriteTest: failed to open %s"), *State->Path);
		return;
	}

	bTestRunning = true;
	UE_LOG(LogTemp, Log, TEXT("Starting DiskWriteTest: %d x %.2f MiB every %.1fs -> %s"), NumWrites, MiBPerWrite, SecondsPerWrite, *State->Path);
	auto WriteMonitorTest = [this, State](float DeltaTime)
	{
		if (State->WritesRemaining <= 0 && !State->bWriteInProgress)
		{
			UE_LOG(LogTemp, Log, TEXT("Finished DiskWriteTest for %s"), *State->Path);
			State->Handle.Reset(); // closes the file before we delete
			IFileManager::Get().Delete(*State->Path);
			bTestRunning = false;
			return false;
		}

		State->TimeSinceLastWrite += DeltaTime;
		if (State->TimeSinceLastWrite >= State->SecondsPerWrite && !State->bWriteInProgress)
		{
			State->bWriteInProgress = true;
			State->TimeSinceLastWrite -= State->SecondsPerWrite;
			State->WritesRemaining--;
			Async(EAsyncExecution::ThreadPool, [State]()
			{
				UE_LOG(LogTemp, Log, TEXT("DiskWriteTest : writing %lld bytes (%d writes remaining)"), State->BytesPerWrite, State->WritesRemaining);
				State->Handle->Write(State->Buffer.GetData(), State->BytesPerWrite);
				State->bWriteInProgress = false;
			});
		}

		return true;
	};
	FTSTicker::GetCoreTicker().AddTicker(TEXT("WriteMonitorTest"), 0.0f, WriteMonitorTest);
}

void FPlatformWriteMonitorModule::OnGetOnScreenMessages(FCoreDelegates::FSeverityMessageMap& OutMessages)
{
	using ESeverity = FCoreDelegates::EOnScreenMessageSeverity;

	auto GetPercentSeverity = [](float Percent)
	{
		if (Percent > 75.0f) return ESeverity::Error;
		if (Percent > 50.0f) return ESeverity::Warning;
		return ESeverity::Info;
	};

	IPlatformWriteMonitorProvider* Provider = GetProvider();

	if (Provider && CachedStats.ByteLimit > 0)
	{
		const float ByteLimitMiB    = CachedStats.ByteLimit / (1024.0f * 1024.0f);
		const float BytesWrittenMiB = ByteLimitMiB - CachedStats.BytesRemaining / (1024.0f * 1024.0f);
		const float BytePercent     = BytesWrittenMiB / ByteLimitMiB * 100.0f;
		const ESeverity Severity    = GetPercentSeverity(BytePercent);
		if (bShowInfoLines || Severity != ESeverity::Info)
		{
			const FString AdvisedStr = CachedStats.AdvisedWriteRate == MAX_uint64 ? TEXT("unlimited") : FString::Printf(TEXT("%.3f MiB/s"), CachedStats.AdvisedWriteRate / (1024.0f * 1024.0f));
			const FString MaxStr     = CachedStats.MaxWriteRate     == MAX_uint64 ? TEXT("unlimited") : FString::Printf(TEXT("%.3f MiB/s"), CachedStats.MaxWriteRate     / (1024.0f * 1024.0f));
			OutMessages.Add(Severity, FText::FromString(
				FString::Printf(TEXT("Platform write: %.1f / %.1f MiB (%.1f%%)  Window: %llumin  Advised: %s  Max: %s"),
					BytesWrittenMiB, ByteLimitMiB, BytePercent, CachedStats.WindowMS / 60000, *AdvisedStr, *MaxStr)));
		}
	}

	if (Provider && CachedStats.OpsLimit > 0)
	{
		const uint32 OpsCount    = CachedStats.OpsLimit - FMath::Min(CachedStats.OpsRemaining, CachedStats.OpsLimit);
		const float OpsPercent   = (float)OpsCount / CachedStats.OpsLimit * 100.0f;
		const ESeverity Severity = GetPercentSeverity(OpsPercent);
		if (bShowInfoLines || Severity != ESeverity::Info)
		{
			OutMessages.Add(Severity, FText::FromString(
				FString::Printf(TEXT("Platform write: %u / %u ops (%.1f%%)  Advised: %u ops/min"),
					OpsCount, CachedStats.OpsLimit, OpsPercent, CachedStats.AdvisedOpsRate)));
		}
	}

	if (bShowInfoLines)
	{
		if (Provider == nullptr)
		{
			OutMessages.Add(ESeverity::Info, FText::FromString(TEXT("Platform write: no registered platform provider")));
			return;
		}

		TArray<FString> ExtraLines;
		Provider->GetDebugLines(ExtraLines);
		for (const FString& Line : ExtraLines)
		{
			OutMessages.Add(ESeverity::Info, FText::FromString(Line));
		}

		if (bTestRunning)
		{
			OutMessages.Add(ESeverity::Warning, FText::FromString(TEXT("Platform write: debug test running...")));
		}
	}
}

#endif // !UE_BUILD_SHIPPING


IMPLEMENT_MODULE(FPlatformWriteMonitorModule, PlatformWriteMonitor);
