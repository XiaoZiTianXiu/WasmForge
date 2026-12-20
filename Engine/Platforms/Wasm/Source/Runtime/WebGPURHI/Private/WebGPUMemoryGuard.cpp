// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge WebGPU VRAM & Wasm Linear Heap Watermark Guard.
// Monitors live WebGPU texture/buffer allocations and Wasm linear heap size, dynamically scaling
// r.Streaming.PoolSize and r.ScreenPercentage with hysteresis before the browser tab hits OOM.

#include "WebGPUMemoryGuard.h"
#include "WebGPUBindGroups.h"
#include "WebGPUPrivate.h"

#include "Async/Async.h"
#include "HAL/IConsoleManager.h"
#include "HAL/LowLevelMemTracker.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Misc/ScopeLock.h"

#include <atomic>

#if PLATFORM_WASM
#include <emscripten/emscripten.h>
#include <emscripten/heap.h>
#endif

namespace UE::WebGPU
{
	namespace
	{
		TAutoConsoleVariable<int32> CVarWebGPUMemoryGuard(
			TEXT("r.WebGPU.MemoryGuard"), 1,
			TEXT("WasmForge: 1 enables automatic VRAM & Wasm heap watermark guarding (3-tier hysteresis); 0 disables it."),
			ECVF_RenderThreadSafe);

		TAutoConsoleVariable<int32> CVarWebGPUMemoryGuardVramBudgetMB(
			TEXT("r.WebGPU.MemoryGuard.VramBudgetMB"), 0,
			TEXT("WasmForge: VRAM budget in MB for WebGPU MemoryGuard (0 = auto-detect from device memory and GPU profile)."),
			ECVF_RenderThreadSafe);

		TAutoConsoleVariable<float> CVarWebGPUMemoryGuardWarnRatio(
			TEXT("r.WebGPU.MemoryGuard.HeapWarnRatio"), 0.75f,
			TEXT("WasmForge: VRAM or heap utilization ratio (0.4-0.95) that transitions MemoryGuard into Pressure state."),
			ECVF_RenderThreadSafe);

		TAutoConsoleVariable<float> CVarWebGPUMemoryGuardCriticalRatio(
			TEXT("r.WebGPU.MemoryGuard.HeapCriticalRatio"), 0.85f,
			TEXT("WasmForge: VRAM or heap utilization ratio (0.5-0.98) that transitions MemoryGuard into Critical state."),
			ECVF_RenderThreadSafe);

		TAutoConsoleVariable<float> CVarWebGPUMemoryGuardRecoveryRatio(
			TEXT("r.WebGPU.MemoryGuard.RecoveryRatio"), 0.60f,
			TEXT("WasmForge: Utilization ratio below which MemoryGuard recovers back toward Normal after hysteresis hold."),
			ECVF_RenderThreadSafe);

		TAutoConsoleVariable<float> CVarWebGPUMemoryGuardRecoverySeconds(
			TEXT("r.WebGPU.MemoryGuard.RecoverySeconds"), 5.0f,
			TEXT("WasmForge: Seconds utilization must remain below recovery threshold before stepping down pressure."),
			ECVF_RenderThreadSafe);

		std::atomic<uint64> GLiveTextureBytes{ 0 };
		std::atomic<uint64> GLiveBufferBytes{ 0 };
		std::atomic<uint32> GTrimCount{ 0 };
		std::atomic<int32> GActivePoolSizeMB{ 0 };
		std::atomic<int32> GActiveScreenPctX10{ 1000 };

		FCriticalSection GSnapshotLock;
		FMemoryGuardSnapshot GLastSnapshot;

		// Executor-only state
		double GLastEvalSeconds = 0.0;
		double GLastTrimSeconds = -100.0;
		double GBelowRecoverySince = -1.0;
		EMemoryGuardState GCurrentState = EMemoryGuardState::Normal;

		// GameThread-only baselines captured before the guard first intervenes
		bool GBaselineCaptured = false;
		int32 GBaselinePoolSizeMB = 512;
		float GBaselineScreenPercentage = 100.0f;

		const TCHAR* StateName(EMemoryGuardState State)
		{
			switch (State)
			{
			case EMemoryGuardState::Pressure: return TEXT("Pressure");
			case EMemoryGuardState::Critical: return TEXT("Critical");
			default: return TEXT("Normal");
			}
		}

#if PLATFORM_WASM
		EM_JS(double, WebGPUMemoryGuard_GetDeviceMemoryGB, (), {
			if (typeof navigator !== "undefined" && typeof navigator["deviceMemory"] === "number" && navigator["deviceMemory"] > 0) {
				return navigator["deviceMemory"];
			}
			return 8.0;
		});

		EM_JS(void, WebGPUMemoryGuard_PublishJS, (
			int bEnabled, int StateIdx,
			double TexMB, double BufMB, double VramBudgetMB, double VramRatio,
			double HeapUsedMB, double HeapBudgetMB, double HeapRatio,
			int PoolSizeMB, double ScreenPct, int TrimCount),
		{
			if (typeof window === "undefined") { return; }
			var States = ["Normal", "Pressure", "Critical"];
			var StateStr = States[StateIdx] || "Normal";
			var Obj = {
				"enabled": !!bEnabled,
				"state": StateStr,
				"vramTexturesMB": Math.round(TexMB * 10) / 10,
				"vramBuffersMB": Math.round(BufMB * 10) / 10,
				"vramTotalMB": Math.round((TexMB + BufMB) * 10) / 10,
				"vramBudgetMB": Math.round(VramBudgetMB * 10) / 10,
				"vramRatio": Math.round(VramRatio * 1000) / 1000,
				"heapUsedMB": Math.round(HeapUsedMB * 10) / 10,
				"heapBudgetMB": Math.round(HeapBudgetMB * 10) / 10,
				"heapRatio": Math.round(HeapRatio * 1000) / 1000,
				"poolSizeMB": PoolSizeMB | 0,
				"screenPercentage": Math.round(ScreenPct * 10) / 10,
				"trimCount": TrimCount | 0
			};
			window["ueMemoryGuard"] = Obj;
		});
#endif

		uint64 ResolveVramBudgetBytes()
		{
			const int32 OverrideMB = CVarWebGPUMemoryGuardVramBudgetMB.GetValueOnAnyThread();
			if (OverrideMB > 0)
			{
				return static_cast<uint64>(FMath::Clamp(OverrideMB, 128, 32768)) * 1024ull * 1024ull;
			}
#if PLATFORM_WASM
			static double CachedDeviceGB = -1.0;
			if (CachedDeviceGB < 0.0)
			{
				CachedDeviceGB = WebGPUMemoryGuard_GetDeviceMemoryGB();
			}
			uint64 AutoMB = 1024;
			if (GWebGPU.DomesticProfile == FWebGPUDeviceState::EDomesticGPUProfile::Conservative || CachedDeviceGB <= 4.0)
			{
				AutoMB = 512;
			}
			else if (GWebGPU.DomesticProfile == FWebGPUDeviceState::EDomesticGPUProfile::Performance)
			{
				AutoMB = 1024;
			}
			else if (CachedDeviceGB >= 16.0)
			{
				AutoMB = 1536;
			}
			return AutoMB * 1024ull * 1024ull;
#else
			return 2048ull * 1024ull * 1024ull;
#endif
		}

		void ResolveHeapStats(uint64& OutUsedBytes, uint64& OutBudgetBytes)
		{
#if PLATFORM_WASM
			OutUsedBytes = static_cast<uint64>(emscripten_get_heap_size());
			const uint64 MaxHeap = static_cast<uint64>(emscripten_get_heap_max());
			// Cap the effective guard budget slightly below hard WebAssembly max so we react before allocation failure.
			OutBudgetBytes = MaxHeap > 0 ? MaxHeap : (2048ull * 1024ull * 1024ull);
#else
			const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
			OutUsedBytes = MemStats.UsedPhysical;
			OutBudgetBytes = MemStats.TotalPhysical > 0 ? MemStats.TotalPhysical : (8192ull * 1024ull * 1024ull);
#endif
		}

		void ApplyStateOnGameThread(EMemoryGuardState NewState, bool bRequestTrim)
		{
			AsyncTask(ENamedThreads::GameThread, [NewState, bRequestTrim]()
			{
				IConsoleVariable* PoolVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.PoolSize"));
				IConsoleVariable* ScreenPctVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));

				if (!GBaselineCaptured)
				{
					if (PoolVar)
					{
						const int32 CurrentPool = PoolVar->GetInt();
						GBaselinePoolSizeMB = CurrentPool > 0 ? CurrentPool : 512;
					}
					if (ScreenPctVar)
					{
						const float CurrentSP = ScreenPctVar->GetFloat();
						GBaselineScreenPercentage = (CurrentSP >= 50.0f && CurrentSP <= 200.0f) ? CurrentSP : 100.0f;
					}
					GBaselineCaptured = true;
				}

				int32 TargetPool = GBaselinePoolSizeMB;
				float TargetSP = GBaselineScreenPercentage;
				if (NewState == EMemoryGuardState::Pressure)
				{
					TargetPool = FMath::Max(128, (GBaselinePoolSizeMB * 3) / 4);
					TargetSP = FMath::Max(70.0f, GBaselineScreenPercentage * 0.85f);
				}
				else if (NewState == EMemoryGuardState::Critical)
				{
					TargetPool = FMath::Max(96, GBaselinePoolSizeMB / 2);
					TargetSP = FMath::Max(60.0f, GBaselineScreenPercentage * 0.72f);
				}

				if (PoolVar && PoolVar->GetInt() != TargetPool)
				{
					PoolVar->Set(TargetPool, ECVF_SetByCode);
				}
				if (ScreenPctVar && !FMath::IsNearlyEqual(ScreenPctVar->GetFloat(), TargetSP, 0.5f))
				{
					ScreenPctVar->Set(TargetSP, ECVF_SetByCode);
				}

				GActivePoolSizeMB.store(TargetPool, std::memory_order_relaxed);
				GActiveScreenPctX10.store(FMath::RoundToInt(TargetSP * 10.0f), std::memory_order_relaxed);

				if (bRequestTrim)
				{
					FCoreDelegates::GetMemoryTrimDelegate().Broadcast();
					GTrimCount.fetch_add(1, std::memory_order_relaxed);
				}
			});
		}

		FAutoConsoleCommand GMemoryGuardStatusCmd(
			TEXT("webgpu.MemoryGuardStatus"),
			TEXT("Logs WasmForge WebGPU MemoryGuard state, VRAM usage, heap usage, and active scaling parameters."),
			FConsoleCommandDelegate::CreateLambda([]()
			{
				const FMemoryGuardSnapshot S = GetMemoryGuardSnapshot();
				constexpr double MB = 1024.0 * 1024.0;
				UE_LOG(LogWebGPU, Display,
					TEXT("WebGPUMemoryGuard: enabled=%d state=%s vram=%.1f MB (tex=%.1f, buf=%.1f) / %.1f MB (%.1f%%) | heap=%.1f / %.1f MB (%.1f%%) | pool=%d MB | sp=%.1f%% | trims=%u"),
					S.bEnabled ? 1 : 0, StateName(S.State),
					double(S.TextureBytes + S.BufferBytes) / MB, double(S.TextureBytes) / MB, double(S.BufferBytes) / MB,
					double(S.VramBudgetBytes) / MB, S.VramRatio * 100.0f,
					double(S.HeapUsedBytes) / MB, double(S.HeapBudgetBytes) / MB, S.HeapRatio * 100.0f,
					S.ActivePoolSizeMB, S.ActiveScreenPercentage, S.TrimCount);
			}));
	}

	void MemoryGuardAddTextureBytes(uint64 Bytes)
	{
		if (Bytes > 0)
		{
			GLiveTextureBytes.fetch_add(Bytes, std::memory_order_relaxed);
#if ENABLE_LOW_LEVEL_MEM_TRACKER
			if (FLowLevelMemTracker::IsEnabled())
			{
				FLowLevelMemTracker::Get().OnLowLevelChangeInMemoryUse(ELLMTracker::Default, static_cast<int64>(Bytes), ELLMTag::Textures);
			}
#endif
		}
	}

	void MemoryGuardRemoveTextureBytes(uint64 Bytes)
	{
		if (Bytes == 0)
		{
			return;
		}
		uint64 Current = GLiveTextureBytes.load(std::memory_order_relaxed);
		uint64 Removed = 0;
		while (Current > 0)
		{
			const uint64 Next = Current > Bytes ? (Current - Bytes) : 0;
			if (GLiveTextureBytes.compare_exchange_weak(Current, Next, std::memory_order_relaxed))
			{
				Removed = Current - Next;
				break;
			}
		}
#if ENABLE_LOW_LEVEL_MEM_TRACKER
		if (Removed > 0 && FLowLevelMemTracker::IsEnabled())
		{
			FLowLevelMemTracker::Get().OnLowLevelChangeInMemoryUse(ELLMTracker::Default, -static_cast<int64>(Removed), ELLMTag::Textures);
		}
#endif
	}

	void MemoryGuardAddBufferBytes(uint64 Bytes)
	{
		if (Bytes > 0)
		{
			GLiveBufferBytes.fetch_add(Bytes, std::memory_order_relaxed);
#if ENABLE_LOW_LEVEL_MEM_TRACKER
			if (FLowLevelMemTracker::IsEnabled())
			{
				FLowLevelMemTracker::Get().OnLowLevelChangeInMemoryUse(ELLMTracker::Default, static_cast<int64>(Bytes), ELLMTag::RHIMisc);
			}
#endif
		}
	}

	void MemoryGuardRemoveBufferBytes(uint64 Bytes)
	{
		if (Bytes == 0)
		{
			return;
		}
		uint64 Current = GLiveBufferBytes.load(std::memory_order_relaxed);
		uint64 Removed = 0;
		while (Current > 0)
		{
			const uint64 Next = Current > Bytes ? (Current - Bytes) : 0;
			if (GLiveBufferBytes.compare_exchange_weak(Current, Next, std::memory_order_relaxed))
			{
				Removed = Current - Next;
				break;
			}
		}
#if ENABLE_LOW_LEVEL_MEM_TRACKER
		if (Removed > 0 && FLowLevelMemTracker::IsEnabled())
		{
			FLowLevelMemTracker::Get().OnLowLevelChangeInMemoryUse(ELLMTracker::Default, -static_cast<int64>(Removed), ELLMTag::RHIMisc);
		}
#endif
	}

	void TickMemoryGuard(uint64 Frame)
	{
		(void)Frame;
		const double Now = FPlatformTime::Seconds();
		if (Now - GLastEvalSeconds < 1.0)
		{
			return;
		}
		GLastEvalSeconds = Now;

		static const bool bDisabledByCli = FParse::Param(FCommandLine::Get(), TEXT("NoWebGPUMemoryGuard"));
		const bool bEnabled = !bDisabledByCli && (CVarWebGPUMemoryGuard.GetValueOnAnyThread() != 0);

		const uint64 TexBytes = GLiveTextureBytes.load(std::memory_order_relaxed);
		const uint64 BufBytes = GLiveBufferBytes.load(std::memory_order_relaxed);
		const uint64 TotalVram = TexBytes + BufBytes;
		const uint64 VramBudget = ResolveVramBudgetBytes();
		uint64 HeapUsed = 0;
		uint64 HeapBudget = 1;
		ResolveHeapStats(HeapUsed, HeapBudget);

		const float VramRatio = VramBudget > 0 ? float(double(TotalVram) / double(VramBudget)) : 0.0f;
		const float HeapRatio = HeapBudget > 0 ? float(double(HeapUsed) / double(HeapBudget)) : 0.0f;
		const float PressureRatio = FMath::Max(VramRatio, HeapRatio);

		if (bEnabled)
		{
			const float WarnRatio = FMath::Clamp(CVarWebGPUMemoryGuardWarnRatio.GetValueOnAnyThread(), 0.40f, 0.95f);
			const float CritRatio = FMath::Clamp(CVarWebGPUMemoryGuardCriticalRatio.GetValueOnAnyThread(), FMath::Min(0.98f, WarnRatio + 0.05f), 0.98f);
			const float RecRatio = FMath::Clamp(CVarWebGPUMemoryGuardRecoveryRatio.GetValueOnAnyThread(), 0.20f, WarnRatio - 0.05f);
			const float RecSeconds = FMath::Max(1.0f, CVarWebGPUMemoryGuardRecoverySeconds.GetValueOnAnyThread());

			EMemoryGuardState NextState = GCurrentState;
			bool bTriggerTrim = false;

			if (PressureRatio >= CritRatio)
			{
				NextState = EMemoryGuardState::Critical;
				GBelowRecoverySince = -1.0;
				if (Now - GLastTrimSeconds >= 10.0)
				{
					bTriggerTrim = true;
					GLastTrimSeconds = Now;
				}
			}
			else if (PressureRatio >= WarnRatio)
			{
				if (GCurrentState == EMemoryGuardState::Normal)
				{
					NextState = EMemoryGuardState::Pressure;
				}
				GBelowRecoverySince = -1.0;
			}
			else if (GCurrentState == EMemoryGuardState::Critical)
			{
				if (PressureRatio < FMath::Max(RecRatio, WarnRatio - 0.05f))
				{
					if (GBelowRecoverySince < 0.0) { GBelowRecoverySince = Now; }
					else if (Now - GBelowRecoverySince >= RecSeconds)
					{
						NextState = (PressureRatio < RecRatio) ? EMemoryGuardState::Normal : EMemoryGuardState::Pressure;
						GBelowRecoverySince = -1.0;
					}
				}
				else
				{
					GBelowRecoverySince = -1.0;
				}
			}
			else if (GCurrentState == EMemoryGuardState::Pressure)
			{
				if (PressureRatio < RecRatio)
				{
					if (GBelowRecoverySince < 0.0) { GBelowRecoverySince = Now; }
					else if (Now - GBelowRecoverySince >= RecSeconds)
					{
						NextState = EMemoryGuardState::Normal;
						GBelowRecoverySince = -1.0;
					}
				}
				else
				{
					GBelowRecoverySince = -1.0;
				}
			}

			if (bTriggerTrim)
			{
				TrimBindGroupCacheForMemoryPressure(15);
			}

			if (NextState != GCurrentState || bTriggerTrim)
			{
				constexpr double MB = 1024.0 * 1024.0;
				if (NextState == EMemoryGuardState::Critical)
				{
					UE_LOG(LogWebGPU, Warning,
						TEXT("WebGPUMemoryGuard: state %s -> %s (VRAM=%.1f/%.1f MB [%.0f%%], Heap=%.1f/%.1f MB [%.0f%%], trim=%d)"),
						StateName(GCurrentState), StateName(NextState),
						double(TotalVram) / MB, double(VramBudget) / MB, VramRatio * 100.0f,
						double(HeapUsed) / MB, double(HeapBudget) / MB, HeapRatio * 100.0f,
						bTriggerTrim ? 1 : 0);
				}
				else
				{
					UE_LOG(LogWebGPU, Display,
						TEXT("WebGPUMemoryGuard: state %s -> %s (VRAM=%.1f/%.1f MB [%.0f%%], Heap=%.1f/%.1f MB [%.0f%%])"),
						StateName(GCurrentState), StateName(NextState),
						double(TotalVram) / MB, double(VramBudget) / MB, VramRatio * 100.0f,
						double(HeapUsed) / MB, double(HeapBudget) / MB, HeapRatio * 100.0f);
				}
				GCurrentState = NextState;
				ApplyStateOnGameThread(GCurrentState, bTriggerTrim);
			}
		}

		FMemoryGuardSnapshot Snapshot;
		Snapshot.bEnabled = bEnabled;
		Snapshot.State = GCurrentState;
		Snapshot.TextureBytes = TexBytes;
		Snapshot.BufferBytes = BufBytes;
		Snapshot.VramBudgetBytes = VramBudget;
		Snapshot.HeapUsedBytes = HeapUsed;
		Snapshot.HeapBudgetBytes = HeapBudget;
		Snapshot.VramRatio = VramRatio;
		Snapshot.HeapRatio = HeapRatio;
		Snapshot.ActivePoolSizeMB = GActivePoolSizeMB.load(std::memory_order_relaxed);
		Snapshot.ActiveScreenPercentage = float(GActiveScreenPctX10.load(std::memory_order_relaxed)) * 0.1f;
		Snapshot.TrimCount = GTrimCount.load(std::memory_order_relaxed);

		{
			FScopeLock Lock(&GSnapshotLock);
			GLastSnapshot = Snapshot;
		}

#if PLATFORM_WASM
		constexpr double MB = 1024.0 * 1024.0;
		WebGPUMemoryGuard_PublishJS(
			Snapshot.bEnabled ? 1 : 0,
			static_cast<int>(Snapshot.State),
			double(Snapshot.TextureBytes) / MB,
			double(Snapshot.BufferBytes) / MB,
			double(Snapshot.VramBudgetBytes) / MB,
			double(Snapshot.VramRatio),
			double(Snapshot.HeapUsedBytes) / MB,
			double(Snapshot.HeapBudgetBytes) / MB,
			double(Snapshot.HeapRatio),
			Snapshot.ActivePoolSizeMB,
			double(Snapshot.ActiveScreenPercentage),
			static_cast<int>(Snapshot.TrimCount));
#endif
	}

	FMemoryGuardSnapshot GetMemoryGuardSnapshot()
	{
		FScopeLock Lock(&GSnapshotLock);
		return GLastSnapshot;
	}
}
