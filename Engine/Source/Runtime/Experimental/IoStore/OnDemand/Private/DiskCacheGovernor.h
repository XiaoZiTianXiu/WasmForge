// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/CoreMiscDefines.h"
#include "HAL/CriticalSection.h"
#include "Templates/UniquePtr.h"
#include <atomic>

namespace UE::IoStore
{

////////////////////////////////////////////////////////////////////////////////
class IDiskCacheGovernor
{
public:
	struct FAllowance
	{
		uint32	Bytes = 16 << 20;
		uint32	Ops = 32;
		uint32	Seconds = 60;
	};

	struct FDemand
	{
		uint8	Threshold = 30;
		uint8	Boost = 60;
		uint8	SuperBoost = 87;
	};

	struct FConfig
	{
		FAllowance	Allowance;
		FDemand		Demand;
		uint32		CommitBufferSize = 0;
	};

	virtual				~IDiskCacheGovernor() = default;
	virtual void		ConfigureStreamingCache(const FConfig& Config) = 0;
	virtual int32		TryBeginWriteToStreamingCache(uint32 DemandPercent, uint32 MinAllowanceBytes = 0, uint32 MaxAllowanceBytes = 0) = 0;
	virtual int32		EndWriteToStreamingCache(uint32 UnusedAllowance, uint32 PostFlushDemand) = 0;
	virtual void		OnInstallCacheFlushed(uint64 ByteCount, uint32 OpCount) = 0;
	virtual int32		TryBeginWriteToInstallCache(uint32 DemandPercent, uint32 MinAllowanceBytes = 0, uint32 MaxAllowanceBytes = 0) = 0;
	virtual int32		EndWriteToInstallCache(uint32 UnusedAllowance, uint32 PostFlushDemand) = 0;

	static TUniquePtr<IDiskCacheGovernor> MakeDiskCacheGovernor();
};


////////////////////////////////////////////////////////////////////////////////
class FDiskCacheGovernor : public IDiskCacheGovernor
{
public:
			FDiskCacheGovernor();
			UE_NONCOPYABLE(FDiskCacheGovernor);

	void	ConfigureStreamingCache(const FConfig& Config) override;
	int32	TryBeginWriteToStreamingCache(uint32 DemandPercent, uint32 MinAllowanceBytes, uint32 MaxAllowanceBytes) override;
	int32	EndWriteToStreamingCache(uint32 UnusedAllowance, uint32 PostFlushDemand) override;
	void	OnInstallCacheFlushed(uint64 ByteCount, uint32 OpCount) override;

	int32	TryBeginWriteToInstallCache(uint32 DemandPercent, uint32 MinAllowanceBytes, uint32 MaxAllowanceBytes) override { return MAX_int32; } // no throttling
	int32	EndWriteToInstallCache(uint32 UnusedAllowance, uint32 PostFlushDemand) override { return 0; }

private:
	struct FCacheState;

	static void		Configure(FCacheState& CacheState, const FConfig& Config);
	static int32	TryBeginWrite(FCacheState& CacheState, uint32 DemandPercent, int64 Cycles);
	static int32	TryBeginWrite(FCacheState& CacheState, uint32 DemandPercent);
	static int32	EndWrite(struct FCacheState& CacheState, uint32 UnusedAllowance);
	static int32	GetMaxWaitCycles(FCacheState& CacheState);

	struct FCacheState
	{
		enum class EState : uint8
		{
			Waiting,
			Rolling,
		};

		int64				OpInterval = 0;
		int64				PrevCycles = 0;
		uint32				RunOff = 0;
		uint32				OpCount = 0;
		uint32				MaxOpCount = 0;
		uint32				OpAllowance = 0;
		std::atomic_int64_t	CyclesSuspended{0};
		FDemand				Demand;
		EState				State = EState::Waiting;
	};

	FCacheState StreamingCacheState;
};

////////////////////////////////////////////////////////////////////////////////
// IDiskCacheGovernor implementation that paces writes by honoring the live
// FPlatformWriteInfo budget reported by IPlatformWriteMonitorModule each frame.
//
// Manages both IAS (streaming cache) and IAD (install cache) write bandwidth,
// splitting AdvisedWriteRate dynamically based on demand from each system.
class FPlatformWriteMonitorGovernor : public IDiskCacheGovernor
{
public:
	FPlatformWriteMonitorGovernor();
	UE_NONCOPYABLE(FPlatformWriteMonitorGovernor);

	void	ConfigureStreamingCache(const FConfig& InConfig) override;
	int32	TryBeginWriteToStreamingCache(uint32 InDemandPercent, uint32 InMinAllowanceBytes, uint32 InMaxAllowanceBytes) override;
	int32	EndWriteToStreamingCache(uint32 InUnusedAllowance, uint32 InPostFlushDemand) override;
	void	OnInstallCacheFlushed(uint64 InByteCount, uint32 InOpCount) override {}
	int32	TryBeginWriteToInstallCache(uint32 InDemandPercent, uint32 InMinAllowanceBytes, uint32 InMaxAllowanceBytes) override;
	int32	EndWriteToInstallCache(uint32 InUnusedAllowance, uint32 InPostFlushDemand) override;

private:
	struct FSystemState
	{
		const char* Name; // used for debug logging
		uint32	CurrentDemand     = 0;
		double	WriteRate         = 0.0; // bytes/s
		double	OpsRate           = 0.0; // ops/min
		int64	NextAllowedCycles = 0;
		uint32	OpsPerWrite;
		uint32	OpsPerFlush;
		uint32	MinDemandWriteThreshold             = 0; // only used on ops-limited platforms
		int64	NextLowDemandCycles   = 0; // pacing for the low-demand suppression path (see TryBeginWrite)
	};

	// op costs per write cycle derived from JournaledCache.cpp and OnDemandInstallCache.cpp
	static const uint32 IasOpsPerWrite = 1; // WriteFile to .bin
	static const uint32 IasOpsPerFlush = 3; // WriteFile .jrn + CreateFile .jrn reopen + CreateFile .bin reopen
	static const uint32 IadOpsPerWrite = 6; // CreateFile + WriteFile + FlushFile (CAS) + WriteFile x2 + FlushFile (journal)
	static const uint32 IadOpsPerFlush = 0; // each write triggers a flush anyway - we never request one - so it's factored into the write cost instead

	static int32	GetMaxWaitCycles();
	static int32	GetMinWaitCycles();
	static double	GetCappedDeltaTime();

	void	RecomputeRates();
	int32	TryBeginWrite(FSystemState& State, bool bWillFlush, uint32 MinAllowanceBytes = 0, uint32 MaxAllowanceBytes = MAX_int32);
	int32	EndWrite(FSystemState& State);

	mutable FCriticalSection	StatesLock;
	FSystemState			    IasState;
	FSystemState			    IadState;
	uint32					    IasOpCount = 0;
	uint32					    IasMaxWritesBeforeFlush = 1;

	FDemand	Demand;
	float IadBias = 0.2f;	// 0-1 bias for IAD vs IAS
};


} // namespace UE::IoStore
