// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DiskCacheGovernor.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IO/IoStoreOnDemand.h"
#include "Misc/ScopeExit.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Statistics.h"
#include "Modules/ModuleManager.h"
#include "PlatformWriteMonitorModule.h"

float GIasCacheSuspendTimeoutFactor = 0.0f;
static FAutoConsoleVariableRef CVar_IasCacheSuspendTimeoutFactor(
	TEXT("ias.CacheSuspendTimeoutFactor"),
	GIasCacheSuspendTimeoutFactor,
	TEXT("Factor between 0 - 1 for adjusting the streaming cache suspend timeout"));

namespace UE::IoStore
{
////////////////////////////////////////////////////////////////////////////////
TUniquePtr<IDiskCacheGovernor> IDiskCacheGovernor::MakeDiskCacheGovernor()
{
	bool bUsePlatformWriteMonitor = false;
	GConfig->GetBool(TEXT("OnDemandInstall"), TEXT("PlatformWriteGov.Enabled"), bUsePlatformWriteMonitor, GEngineIni);

	if (bUsePlatformWriteMonitor)
	{
		IPlatformWriteMonitorModule* PlatformWriteMonitor = FModuleManager::LoadModulePtr<IPlatformWriteMonitorModule>("PlatformWriteMonitor");
		if (PlatformWriteMonitor != nullptr && PlatformWriteMonitor->GetProvider() != nullptr)
		{
			return MakeUnique<FPlatformWriteMonitorGovernor>();
		}
	}

	return MakeUnique<FDiskCacheGovernor>();
}

////////////////////////////////////////////////////////////////////////////////
FDiskCacheGovernor::FDiskCacheGovernor()
{
	FConfig Cfg;
	ConfigureStreamingCache(Cfg);
}

////////////////////////////////////////////////////////////////////////////////
void FDiskCacheGovernor::ConfigureStreamingCache(const IDiskCacheGovernor::FConfig& Config)
{
	Configure(StreamingCacheState, Config);
}

////////////////////////////////////////////////////////////////////////////////
int32 FDiskCacheGovernor::TryBeginWriteToStreamingCache(uint32 DemandPercent, uint32 /*MinAllowanceBytes*/, uint32 /*MaxAllowanceBytes*/)
{
	return TryBeginWrite(StreamingCacheState, DemandPercent);
}

////////////////////////////////////////////////////////////////////////////////
int32 FDiskCacheGovernor::EndWriteToStreamingCache(uint32 UnusedAllowance, uint32 /*PostFlushDemand*/)
{
	return EndWrite(StreamingCacheState, UnusedAllowance);
}

////////////////////////////////////////////////////////////////////////////////
void FDiskCacheGovernor::Configure(FDiskCacheGovernor::FCacheState& CacheState, const IDiskCacheGovernor::FConfig& Config)
{
	const int64 CycleFreq		= int64(1.0 / FPlatformTime::GetSecondsPerCycle64());
	const FAllowance& Allowance	= Config.Allowance;
	CacheState.Demand			= Config.Demand;

	ON_SCOPE_EXIT
	{
		UE_LOGF(LogIoStoreOnDemand, Log, "Streaming cache write limits, BytesPerPeriod=%u, OpsPerPeriod=%u, Period=%us, Factor=%.2f, BytesPerOp=%u, OpInterval=%ums, MaxOps=%u",
			Allowance.Bytes, Allowance.Ops, Allowance.Seconds, GIasCacheSuspendTimeoutFactor,
			CacheState.OpAllowance, uint32(FPlatformTime::ToMilliseconds64(CacheState.OpInterval)), CacheState.MaxOpCount);
	};

	if (Config.CommitBufferSize == 0)
	{
		CacheState.OpAllowance	= Allowance.Bytes / Allowance.Ops;
		CacheState.OpInterval	= (CycleFreq * Allowance.Seconds) / Allowance.Ops;
		CacheState.MaxOpCount	= 4;
		return;
	}

	// A small commit buffer will make us op bound
	if (uint32 CommitWidth = Config.CommitBufferSize * Allowance.Ops; CommitWidth < Allowance.Bytes)
	{
		CacheState.OpAllowance	= Config.CommitBufferSize;
		CacheState.OpInterval	= (Allowance.Seconds * CycleFreq * 3) / Allowance.Ops;
		CacheState.MaxOpCount	= 1;
		return;
	}

	// Allowance bound.
	const int32 BlockCount		= FMath::Max<int32>(1, Allowance.Bytes / Config.CommitBufferSize);
	const int32 CommitOpCost	= BlockCount * 3;
	CacheState.MaxOpCount		= (Allowance.Ops - CommitOpCost) / BlockCount;
	CacheState.OpAllowance		= Config.CommitBufferSize / CacheState.MaxOpCount;
	CacheState.OpInterval		= (Allowance.Seconds * CycleFreq) / (BlockCount * (CacheState.MaxOpCount - 1));
	CacheState.State			= FCacheState::EState::Waiting;
}

////////////////////////////////////////////////////////////////////////////////
int32 FDiskCacheGovernor::TryBeginWrite(FDiskCacheGovernor::FCacheState& CacheState, uint32 DemandPercent, int64 Cycles)
{
	int64 Interval = CacheState.OpInterval;
	Interval >>= int32(DemandPercent >= CacheState.Demand.Boost);
	Interval >>= int32(DemandPercent >= CacheState.Demand.SuperBoost);
	Interval <<= int32(DemandPercent <= CacheState.Demand.Threshold);

	const int64 Delta = Cycles - CacheState.PrevCycles;
	bool bNotYet = (Delta < Interval);

	// Calculate how much time we are into the shortest poll interval
	int64 Remainder = Delta;
	Interval = GetMaxWaitCycles(CacheState);
	for (; Remainder > Interval; Remainder -= Interval);

	if (bNotYet)
	{
		// We haven't hit the current interval length but might be drawn in if
		// demand increases. So we return a wait that takes us to that.
		return int32(Remainder - Interval);
	}

	// PrevCycles is adjusted so we do not lose any left over time
	CacheState.PrevCycles = Cycles - Remainder;
	CacheState.OpCount++;

	return CacheState.OpAllowance + CacheState.RunOff;
}

////////////////////////////////////////////////////////////////////////////////
int32 FDiskCacheGovernor::TryBeginWrite(FDiskCacheGovernor::FCacheState& CacheState, uint32 DemandPercent)
{
	// A return of >=0 is the allowance of bytes that can be read. Otherwise the
	// value is number of cycles to wait until allowance may be ready.

	if (CacheState.State == FCacheState::EState::Rolling)
	{
		const int64 Cycles = FPlatformTime::Cycles64();
		return TryBeginWrite(CacheState, DemandPercent, Cycles);
	}

	// Check if the cache has been suspended
	if (int64 CyclesSuspended = CacheState.CyclesSuspended.load(std::memory_order_relaxed); CyclesSuspended > 0)
	{
		const int64 Cycles		= FPlatformTime::Cycles64();
		const int64 Delta		= Cycles - CacheState.PrevCycles;
		const int64 Remainder	= CyclesSuspended - Delta;
		const int64 Consumed	= Remainder >= 0 ? Delta : CyclesSuspended;
		CacheState.PrevCycles	= Cycles;

		check(Consumed >= 0);
		CacheState.CyclesSuspended.fetch_sub(Consumed);
		FOnDemandIoBackendStats::Get()->OnCacheSuspended(
			FPlatformTime::ToSeconds64(CacheState.CyclesSuspended.load(std::memory_order_relaxed)));

		if (Remainder > 0)
		{
			return 0 - FMath::Min(int32(Remainder), GetMaxWaitCycles(CacheState));
		}
	}

	// Wait until the demand gets above this threshold
	if (DemandPercent < CacheState.Demand.Threshold)
	{
		return 0 - GetMaxWaitCycles(CacheState);
	}

	CacheState.State		= FCacheState::EState::Rolling;
	CacheState.PrevCycles	= FPlatformTime::Cycles64();
	CacheState.OpCount		= 1;
	CacheState.RunOff		= 0;

	return CacheState.OpAllowance;
}

////////////////////////////////////////////////////////////////////////////////
int32 FDiskCacheGovernor::EndWrite(FDiskCacheGovernor::FCacheState& CacheState, uint32 UnusedAllowance)
{
	CacheState.RunOff = UnusedAllowance;

	// Suspend writing if we have exceeded the max op count or if the install cache has been flushed to disk
	if (CacheState.OpCount >= CacheState.MaxOpCount || CacheState.CyclesSuspended.load(std::memory_order_relaxed) > 0)
	{
		CacheState.State = FCacheState::EState::Waiting;
		return 0 - GetMaxWaitCycles(CacheState);
	}

	return GetMaxWaitCycles(CacheState);
}

////////////////////////////////////////////////////////////////////////////////
int32 FDiskCacheGovernor::GetMaxWaitCycles(FDiskCacheGovernor::FCacheState& CacheState)
{
	// ">> 2" so we check at four times the speed in case of a S.U.P.E.R BOOST
	return int32(CacheState.OpInterval >> 2);
}

////////////////////////////////////////////////////////////////////////////////
void FDiskCacheGovernor::OnInstallCacheFlushed(uint64 ByteCount, uint32 OpCount_Unused)
{
	const double Factor = FMath::Max(0.0, FMath::Min(1.0, double(GIasCacheSuspendTimeoutFactor)));
	if (ByteCount == 0 || Factor <= 0.0 || StreamingCacheState.OpAllowance == 0)
	{
		return;
	}

	// Suspend the streaming cache by computing the number of cycles to wait before the next write
	const double Ops			= double(ByteCount) / double(StreamingCacheState.OpAllowance);
	const double CyclesPerOp	= double(StreamingCacheState.OpInterval);

	if (int64 Cycles = int64(Ops * CyclesPerOp * Factor); Cycles > 0)
	{
		StreamingCacheState.CyclesSuspended.fetch_add(Cycles);
	}
}

////////////////////////////////////////////////////////////////////////////////
FPlatformWriteMonitorGovernor::FPlatformWriteMonitorGovernor()
{
	GConfig->GetFloat(TEXT("OnDemandInstall"), TEXT("PlatformWriteGov.IadBias"), IadBias, GEngineIni);
	IadBias = FMath::Clamp(IadBias, 0.0f, 1.0f);

	IadState.Name        = "IAD";
	IadState.OpsPerWrite = IadOpsPerWrite;
	IadState.OpsPerFlush = IadOpsPerFlush;

	IasState.Name        = "IAS";
	IasState.OpsPerWrite = IasOpsPerWrite;
	IasState.OpsPerFlush = IasOpsPerFlush;

	UE_LOGF(LogIoStoreOnDemand, Log, "PlatformWriteMonitorGovernor: IadBias=%.2f", IadBias);
}

////////////////////////////////////////////////////////////////////////////////
void FPlatformWriteMonitorGovernor::ConfigureStreamingCache(const FConfig& InConfig)
{
	FScopeLock Lock(&StatesLock);

	Demand = InConfig.Demand;

	IasMaxWritesBeforeFlush          = FMath::Max(1u, InConfig.Allowance.Ops / IasOpsPerFlush);
	IasOpCount                       = 0;
	IasState.MinDemandWriteThreshold = Demand.SuperBoost; // only applies on ops-limited platforms
	IasState.NextAllowedCycles       = 0;
	IasState.NextLowDemandCycles     = 0;

	UE_LOGF(LogIoStoreOnDemand, Log, "Ias streaming cache write limits driven by PlatformWriteMonitor, MaxWritesBeforeFlush=%u", IasMaxWritesBeforeFlush);
}

////////////////////////////////////////////////////////////////////////////////
double FPlatformWriteMonitorGovernor::GetCappedDeltaTime()
{
	return FMath::Min(FApp::GetDeltaTime(), 1.0 / 15.0); // max delta 15fps to avoid large ticks
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::GetMaxWaitCycles()
{
	// @todo: need to add some sort of 'cool-off' time in FPlatformWriteInfo as it is likely to be platform-specific
	return int32(FMath::Min(FPlatformTime::SecondsToCycles64(5.0), uint64(MAX_int32)));
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::GetMinWaitCycles()
{
	return int32(FMath::Min(FPlatformTime::SecondsToCycles64(0.001), uint64(MAX_int32)));
}

////////////////////////////////////////////////////////////////////////////////
void FPlatformWriteMonitorGovernor::RecomputeRates()
{
	const FPlatformWriteInfo& Info = IPlatformWriteMonitorModule::Get().GetLatestWriteInfo();

	const bool   bIasBelowMinDemandWriteThreshold = (Info.OpsLimit > 0 && IasState.MinDemandWriteThreshold > 0 && IasState.CurrentDemand < IasState.MinDemandWriteThreshold); // demand is low & we're ops-limited : don't write yet
	const bool   bIasHighDemand     = (IasState.CurrentDemand >= Demand.SuperBoost);

	// compute the weighted demand from Ias and Iad based on demand and our fixed bias
	const double WeightedIad        = (double(IadState.CurrentDemand) / 100.0) * double(IadBias);
	const double WeightedIas        = bIasBelowMinDemandWriteThreshold ? 0.0 : (double(IasState.CurrentDemand) / 100.0) * double(1.0f - IadBias);
	const double WeightedTotal      = WeightedIad + WeightedIas;

	// early out if there is no budget info from platform or neither system needs to write
	if (Info.AdvisedWriteRate == 0 || Info.AdvisedWriteRate == MAX_uint64 || WeightedTotal == 0.0)
	{
		IasState.WriteRate = double(MAX_int32);
		IadState.WriteRate = double(MAX_int32);
		IasState.OpsRate   = double(Info.AdvisedOpsRate);
		IadState.OpsRate   = double(Info.AdvisedOpsRate);
		FOnDemandInstallCacheStats::OnGovernorRatesUpdated(0.0, 0.0, IasState.CurrentDemand, IadState.CurrentDemand);
		return;
	}

	// get normalized weights
	const double IasFraction = WeightedIas / WeightedTotal;
	const double IadFraction = (1.0 - IasFraction);

	// IAS uses the advised rates as its base, with an extra burst on top under very high streaming cache pressure.
	IasState.WriteRate = double(Info.AdvisedWriteRate) * IasFraction;
	IasState.OpsRate   = double(Info.AdvisedOpsRate) * IasFraction;
	if (bIasHighDemand && Info.MaxWriteRate > Info.AdvisedWriteRate && Info.MaxWriteRate != MAX_uint64)
	{
		IasState.WriteRate += double(Info.MaxWriteRate - Info.AdvisedWriteRate) * IasFraction;
	}

	// IAD just uses the advised rates, but clamps the ops rate even during high IAD demand to preserve ops
	IadState.WriteRate = double(Info.AdvisedWriteRate) * IadFraction;
	IadState.OpsRate   = double(Info.AdvisedOpsRate) * FMath::Max(double(IadBias), IadFraction);

	static const double MiB = 1024.0 * 1024.0;
	FOnDemandInstallCacheStats::OnGovernorRatesUpdated( IasState.WriteRate / MiB, IadState.WriteRate / MiB, IasState.CurrentDemand, IadState.CurrentDemand);
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::TryBeginWrite(FSystemState& State, bool bWillFlush, uint32 MinAllowanceBytes, uint32 MaxAllowanceBytes)
{
	const FPlatformWriteInfo& Info = IPlatformWriteMonitorModule::Get().GetLatestWriteInfo();

	static const double MiB = 1024.0 * 1024.0;
	UE_LOGF(LogIoStoreOnDemand, VeryVerbose, "PlatformWriteMonitorGovernor (%s). Demand=%u%%  Rate=%.3fMiB/s  BytesRemaining=%.2fMiB  OpsRemaining=%u  MinAllowance=%u", State.Name, State.CurrentDemand, State.WriteRate / MiB, double(Info.BytesRemaining) / MiB, Info.OpsRemaining, MinAllowanceBytes);

	// helper lambda that logs out why we are waiting
	auto WaitCycles = [&](int32 PositiveCycles, const char* Reason)
	{
		const double WaitSeconds = double(PositiveCycles) * FPlatformTime::GetSecondsPerCycle();
		UE_LOGF(LogIoStoreOnDemand, Log, "PlatformWriteMonitorGovernor (%s). waiting %.3fs : %s", State.Name, WaitSeconds, Reason);
		return -PositiveCycles;
	};

	// if we hit the limits then retry later (panic mode)
	if ( (Info.ByteLimit > 0 && Info.BytesRemaining == 0) || (Info.OpsLimit > 0 && Info.OpsRemaining == 0) )
	{
		return WaitCycles(GetMaxWaitCycles(), "platform limit hit");
	}

	// honor the write interval computed during the previous update
	const int64 Cycles = FPlatformTime::Cycles64();
	if (Cycles < State.NextAllowedCycles)
	{
		const int64 RemainingCycles = State.NextAllowedCycles - Cycles;
		return -int32(FMath::Min(RemainingCycles, int64(MAX_int32)));
	}

	// on non-ops-limited platforms, suppress writes below Demand.Boost to avoid a trickle of tiny writes - but allow a periodic write to flush any accumulated data
	if (Info.OpsLimit == 0 && MinAllowanceBytes == 0 && State.CurrentDemand < Demand.Boost)
	{
		if (Cycles < State.NextLowDemandCycles)
		{
			const int64 RemainingCycles = State.NextLowDemandCycles - Cycles;
			return -int32(FMath::Min(RemainingCycles, int64(MAX_int32)));
		}
		State.NextLowDemandCycles = Cycles + GetMaxWaitCycles();
	}

	// on ops-limited platforms, hold writes until demand crosses the minimum threshold so we don't burn precious ops on tiny writes that can be batched later
	if (Info.OpsLimit > 0 && State.MinDemandWriteThreshold > 0 && State.CurrentDemand < State.MinDemandWriteThreshold)
	{
		return -GetMinWaitCycles(); // @todo: could potentially allow a flush after a certain duration if we have ops to spare, extending NextLowDemandCycles above?
	}

	// set the time between writes to respect the ops rate if we have one, otherwise derive it from the write limits (favoring fewer, larger writes)
	double WriteIntervalSeconds = GetCappedDeltaTime();
	if (Info.OpsLimit > 0 && State.OpsRate > 0.0)
	{
		const double SecondsPerOp = 60.0 / State.OpsRate;
		const uint32 EffectiveOps = State.OpsPerWrite + (bWillFlush ? State.OpsPerFlush : 0u);
		WriteIntervalSeconds = FMath::Max(WriteIntervalSeconds, SecondsPerOp * double(EffectiveOps));
	}
	else if (State.WriteRate > 0.0 && MaxAllowanceBytes > 0)
	{
		WriteIntervalSeconds = double(MaxAllowanceBytes) / State.WriteRate;
	}

	// determine how much we can write in the interval so we respect the write rate and limit
	uint32 WriteAllowance = MaxAllowanceBytes;
	if (State.WriteRate > 0.0)
	{
		WriteAllowance = FMath::Min(WriteAllowance, uint32(State.WriteRate * WriteIntervalSeconds));
	}
	if (Info.ByteLimit > 0)
	{
		WriteAllowance = FMath::Min(WriteAllowance, uint32(FMath::Min(Info.BytesRemaining, uint64(MAX_uint32))));
	}

	// early out if there's nothing to write
	if (WriteAllowance == 0)
	{
		return WaitCycles(GetMinWaitCycles(), "nothing to write");
	}

	// if our computed allowance is too small, wait until we will be able to offer more
	if (MinAllowanceBytes > 0 && WriteAllowance < MinAllowanceBytes)
	{
		const int64 WaitUntilUseful = (State.WriteRate > 0.0)
			? int64(FPlatformTime::SecondsToCycles64(double(MinAllowanceBytes) / State.WriteRate))
			: int64(GetMinWaitCycles());
		return WaitCycles(int32(FMath::Clamp(WaitUntilUseful, int64(GetMinWaitCycles()), int64(MAX_int32))), "allowance below minimum write size");
	}

	State.NextAllowedCycles = Cycles + int64(FPlatformTime::SecondsToCycles64(WriteIntervalSeconds));

	UE_LOGF(LogIoStoreOnDemand, Verbose, "PlatformWriteMonitorGovernor (%s). %.2f MiB pending, allowance is %.4f MiB, next write in %.3fs", State.Name, double(MaxAllowanceBytes) / MiB, double(WriteAllowance) / MiB, WriteIntervalSeconds);

	return int32(WriteAllowance);
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::EndWrite(FSystemState& State)
{
	const uint64 DeltaCycles = FPlatformTime::SecondsToCycles64(GetCappedDeltaTime());
	return int32(FMath::Min(DeltaCycles, uint64(MAX_int32)));
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::TryBeginWriteToStreamingCache(uint32 InDemandPercent, uint32 InMinAllowanceBytes, uint32 InMaxAllowanceBytes)
{
	// early out if there's nothing to write
	if (InMaxAllowanceBytes == 0)
	{
		return 0;
	}

	FScopeLock Lock(&StatesLock);
	IasState.CurrentDemand = InDemandPercent;
	RecomputeRates();
	const bool bWillFlush = ((IasOpCount + 1) >= IasMaxWritesBeforeFlush);
	return TryBeginWrite(IasState, bWillFlush, InMinAllowanceBytes, InMaxAllowanceBytes);
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::EndWriteToStreamingCache(uint32 InUnusedAllowance, uint32 InPostFlushDemand)
{
	FScopeLock Lock(&StatesLock);
	IasState.CurrentDemand  = InPostFlushDemand;
	const int32 WaitCycles  = EndWrite(IasState);
	const bool bDoFlush     = (++IasOpCount >= IasMaxWritesBeforeFlush);
	if (bDoFlush)
	{
		IasOpCount = 0;
		UE_LOGF(LogIoStoreOnDemand, Verbose, "PlatformWriteMonitorGovernor (IAS). requesting cache flush after %u writes", IasMaxWritesBeforeFlush);
		return -WaitCycles;
	}
	return WaitCycles;
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::TryBeginWriteToInstallCache(uint32 InDemandPercent, uint32 InMinAllowanceBytes, uint32 InMaxAllowanceBytes)
{
	// early out if there's nothing to write
	if (InMaxAllowanceBytes == 0)
	{
		return 0;
	}

	FScopeLock Lock(&StatesLock);
	IadState.CurrentDemand = InDemandPercent;
	RecomputeRates();
	return TryBeginWrite(IadState, false, InMinAllowanceBytes, InMaxAllowanceBytes);
}

////////////////////////////////////////////////////////////////////////////////
int32 FPlatformWriteMonitorGovernor::EndWriteToInstallCache(uint32 InUnusedAllowance, uint32 InPostFlushDemand)
{
	FScopeLock Lock(&StatesLock);
	IadState.CurrentDemand = InPostFlushDemand;
	return EndWrite(IadState);
}

} // namespace UE::IoStore
