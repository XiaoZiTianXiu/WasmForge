// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFE2EWarmPool.h"

#include "E2E/MTFE2ELog.h"
#include "E2E/MTFWireMessages.h"
#include "E2E/MTFWireSession.h"
#include "E2E/MTFWorkerLaunchStrategy.h"
#include "GenericPlatform/GenericPlatformCrashContext.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "ModularTest.h"
#include "ModularTestSuite.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/MonitoredProcess.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "ModularTestLog.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace UE::MTF::E2E
{
	TOptional<FGuid> ParseExplicitSessionSeed(const TCHAR* CommandLine)
	{
		FString SeedValue;
		FGuid SeededGuid;
		if (FParse::Value(CommandLine, TEXT("MTF.E2E.SessionGuid="), SeedValue) && FGuid::Parse(SeedValue, SeededGuid) && SeededGuid.IsValid())
		{
			return SeededGuid;
		}

		return TOptional<FGuid>();
	}

	FGuid ResolvePoolSessionGuid(const TCHAR* CommandLine, bool bInSession, const FGuid& AppSessionId)
	{
		const TOptional<FGuid> Seed = ParseExplicitSessionSeed(CommandLine);
		if (Seed.IsSet())
		{
			return Seed.GetValue();
		}

		if (bInSession && AppSessionId.IsValid())
		{
			return AppSessionId;
		}

		return FGuid::NewGuid();
	}

	bool ShouldResetOnRecycle(EWorkerLifetime Lifetime)
	{
		return Lifetime != EWorkerLifetime::Foreign;
	}

	bool ShouldShutdownOnKill(EWorkerLifetime Lifetime)
	{
		return Lifetime == EWorkerLifetime::Borrowed;
	}

	// 3 is FWindowsPlatformMisc::RequestExitWithStatus's GIsCriticalError convention and only fires on Windows; a Unix crash (SIGSEGV, SIGABRT, SIGKILL) surfaces as -1 instead, since FProcState::Wait maps any non-CLD_EXITED status to -1.
	FString ClassifyWorkerExitCode(int32 ExitCode)
	{
		switch (ExitCode)
		{
		case 0:
			return TEXT("clean exit (code 0)");

#if PLATFORM_WINDOWS
		case 3:
			return TEXT("crashed - Windows engine critical-error exit (code 3)");
#endif

		case -1:
			return TEXT("exited without a readable exit code (code -1)");

		case ECrashExitCodes::CrashDuringStaticInit:
			return FString::Printf(TEXT("crashed during static initialization, before crash reporting could run (code %d)"), static_cast<int32>(ECrashExitCodes::CrashDuringStaticInit));

		case ECrashExitCodes::CrashReporterCrashed:
			return FString::Printf(TEXT("crash reporter crashed while handling a crash (code %d)"), static_cast<int32>(ECrashExitCodes::CrashReporterCrashed));

		case ECrashExitCodes::CrashHandlerCrashed:
			return FString::Printf(TEXT("crash handler crashed while handling a crash (code %d)"), static_cast<int32>(ECrashExitCodes::CrashHandlerCrashed));

		default:
			return FString::Printf(TEXT("exited with code %d"), ExitCode);
		}
	}

	// No default arm: -Wswitch reports a state added without a label here.
	static const TCHAR* LexToString(EWarmPoolSlotState State)
	{
		switch (State)
		{
		case EWarmPoolSlotState::Spawning:      return TEXT("Spawning");
		case EWarmPoolSlotState::Idle:          return TEXT("Idle");
		case EWarmPoolSlotState::Disconnecting: return TEXT("Disconnecting");
		case EWarmPoolSlotState::Resetting:     return TEXT("Resetting");
		case EWarmPoolSlotState::Failed:        return TEXT("Failed");
		}

		return TEXT("Unknown");
	}

	FMTFE2EWarmPool::FMTFE2EWarmPool()
	{
		SessionGuid = ResolvePoolSessionGuid(FCommandLine::Get(), !FApp::IsStandalone(), FApp::GetSessionId());

		// A standalone-but-seeded controller (explicit -MTF.E2E.SessionGuid) expects co-session workers to find/claim; a plain standalone editor self-spawns.
		bExpectsCoSessionWorkers = ParseExplicitSessionSeed(FCommandLine::Get()).IsSet() || !FApp::IsStandalone();

		// Gauntlet (or any external owner) reaps the worker processes it spawned, so adopt them Foreign - MTF only drops tracking on release instead of shutting them down.
		bAdoptCoSessionWorkersForeign = FParse::Param(FCommandLine::Get(), TEXT("MTF.E2E.AdoptForeign"));

		WireSession = MakeUnique<FMTFWireSession>();
		WireSession->Start(SessionGuid);

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: ctor session=%ls", *SessionGuid.ToString(EGuidFormats::Digits));
	}

#if !UE_BUILD_SHIPPING
	FMTFE2EWarmPool::FMTFE2EWarmPool(const FGuid& InSessionGuid)
	{
		SessionGuid = InSessionGuid;

		WireSession = MakeUnique<FMTFWireSession>();
		WireSession->Start(SessionGuid);

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: ctor private session=%ls", *SessionGuid.ToString(EGuidFormats::Digits));
	}
#endif

	FMTFE2EWarmPool::~FMTFE2EWarmPool()
	{
		ShutdownAll();
	}

	bool FMTFE2EWarmPool::HasSlots() const
	{
		return Slots.Num() > 0;
	}

	int32 FMTFE2EWarmPool::GetSlotCount() const
	{
		return Slots.Num();
	}

	int32 FMTFE2EWarmPool::GetIdleClientCount() const
	{
		int32 Count = 0;
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.State == EWarmPoolSlotState::Idle && !Slot.bClaimed && Slot.RoleTag != UE::MTF::E2E::NAME_Server)
			{
				++Count;
			}
		}
		return Count;
	}

	bool FMTFE2EWarmPool::HasIdleServer() const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.State == EWarmPoolSlotState::Idle && !Slot.bClaimed && Slot.RoleTag == UE::MTF::E2E::NAME_Server)
			{
				return true;
			}
		}
		return false;
	}

	bool FMTFE2EWarmPool::IsClaimedSlotAlive(FName RoleTag) const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.bClaimed && Slot.RoleTag == RoleTag)
			{
				return true;
			}
		}
		return false;
	}

	FString FMTFE2EWarmPool::GetLastDeathReason(FName RoleTag)
	{
		FString Reason;
		LastDeathReasonPerRole.RemoveAndCopyValue(RoleTag, Reason);
		return Reason;
	}

	FMessageAddress FMTFE2EWarmPool::GetClaimedWorkerAddress(FName RoleTag, const FGuid& ConfigurationGuid) const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (!Slot.bClaimed)
			{
				continue;
			}

			if (Slot.RoleTag != RoleTag)
			{
				continue;
			}

			if (Slot.LoadedConfigurationGuid != ConfigurationGuid)
			{
				continue;
			}

			return Slot.WorkerAddr;
		}

		return FMessageAddress();
	}

	bool FMTFE2EWarmPool::IsSlotDisconnecting(FName RoleTag) const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag == RoleTag && Slot.State == EWarmPoolSlotState::Disconnecting)
			{
				return true;
			}
		}

		return false;
	}

	bool FMTFE2EWarmPool::IsSlotResetting(FName RoleTag) const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag == RoleTag && Slot.State == EWarmPoolSlotState::Resetting)
			{
				return true;
			}
		}
		return false;
	}

	bool FMTFE2EWarmPool::IsClaimedSlotRecycling(FName RoleTag, const FGuid& ConfigurationGuid) const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (!Slot.bClaimed || Slot.RoleTag != RoleTag || Slot.LoadedConfigurationGuid != ConfigurationGuid)
			{
				continue;
			}

			if (Slot.State == EWarmPoolSlotState::Resetting || Slot.State == EWarmPoolSlotState::Disconnecting)
			{
				return true;
			}
		}

		return false;
	}

	void FMTFE2EWarmPool::NotifySlotStdout(FName RoleTag)
	{
		const double Now = FPlatformTime::Seconds();

		FScopeLock Lock(&LastStdoutLock);
		LastStdoutTimePerRole.Add(RoleTag, Now);
	}

	double FMTFE2EWarmPool::GetLastStdoutTime(FName RoleTag) const
	{
		FScopeLock Lock(&LastStdoutLock);
		if (const double* Time = LastStdoutTimePerRole.Find(RoleTag))
		{
			return *Time;
		}
		return 0.0;
	}

	void FMTFE2EWarmPool::KickPreSpawn()
	{
		const double Now = FPlatformTime::Seconds();

		auto LaunchSlot = [this, Now](FName RoleTag, const FString& Cmdline)
		{
			const FString WorkerExe = UE::MTF::E2E::GetWorkerExecutable(RoleTag);

			FWarmPoolSlot Slot;
			Slot.RoleTag = RoleTag;
			Slot.SpawnTime = Now;
			Slot.LoadedConfigurationGuid = UE::MTF::FoldTimeoutStateIntoConfigGuid(FGuid());
			Slot.Process = MakeUnique<FMonitoredProcess>(WorkerExe, Cmdline, /*bHidden=*/true, /*bCreatePipes=*/true);

			Slot.Process->OnOutput().BindLambda([this, RoleTag](FString Line)
			{
				NotifySlotStdout(RoleTag);
			});

			NotifySlotStdout(RoleTag);

			if (Slot.Process->Launch())
			{
				Slot.State = EWarmPoolSlotState::Spawning;
				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: spawned %ls worker, cmdline='%ls'", *RoleTag.ToString(), *Cmdline);
			}
			else
			{
				Slot.State = EWarmPoolSlotState::Failed;
				UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: Launch failed for %ls worker (exe='%ls')", *RoleTag.ToString(), *WorkerExe);
			}
			Slots.Add(MoveTemp(Slot));
		};

		LaunchSlot(UE::MTF::E2E::NAME_Server, UE::MTF::E2E::BuildPreSpawnServerCmdline(SessionGuid));
		LaunchSlot(UE::MTF::E2E::ClientRoleName(0), UE::MTF::E2E::BuildPreSpawnClientCmdline(0, SessionGuid));
	}

	void FMTFE2EWarmPool::ProgressAllSlots()
	{
		const double Now = FPlatformTime::Seconds();

		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double Scale = UE::MTF::GetEffectiveTimeoutScale();
		const double WorkerSilentSeconds = Settings->WorkerSilentSeconds * Scale;

		for (int32 SlotIndex = Slots.Num() - 1; SlotIndex >= 0; --SlotIndex)
		{
			ProgressSlotImpl(SlotIndex, Now, WorkerSilentSeconds);
		}
	}

	void FMTFE2EWarmPool::ProgressClaimedSlot(FName RoleTag)
	{
		const double Now = FPlatformTime::Seconds();

		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double Scale = UE::MTF::GetEffectiveTimeoutScale();
		const double WorkerSilentSeconds = Settings->WorkerSilentSeconds * Scale;

		for (int32 SlotIndex = 0; SlotIndex < Slots.Num(); ++SlotIndex)
		{
			if (Slots[SlotIndex].RoleTag != RoleTag || !Slots[SlotIndex].bClaimed)
			{
				continue;
			}

			ProgressSlotImpl(SlotIndex, Now, WorkerSilentSeconds);
			return;
		}
	}

	void FMTFE2EWarmPool::ProgressTransientSlots()
	{
		const double Now = FPlatformTime::Seconds();

		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double Scale = UE::MTF::GetEffectiveTimeoutScale();
		const double WorkerSilentSeconds = Settings->WorkerSilentSeconds * Scale;

		for (int32 SlotIndex = Slots.Num() - 1; SlotIndex >= 0; --SlotIndex)
		{
			const EWarmPoolSlotState State = Slots[SlotIndex].State;

			if (State == EWarmPoolSlotState::Resetting || State == EWarmPoolSlotState::Disconnecting)
			{
				ProgressSlotImpl(SlotIndex, Now, WorkerSilentSeconds);
			}
		}
	}

	void FMTFE2EWarmPool::ProgressSlotImpl(int32 SlotIndex, double Now, double WorkerSilentSeconds)
	{
		FWarmPoolSlot& Slot = Slots[SlotIndex];

		// A slot whose Launch() failed never ran; treating it as a live death would misreport it as a clean exit.
		if (Slot.State != EWarmPoolSlotState::Failed && Slot.Process.IsValid() && !Slot.Process->Update())
		{
			const FString DeathReason = ClassifyWorkerExitCode(Slot.Process->GetReturnCode());
			LastDeathReasonPerRole.Add(Slot.RoleTag, DeathReason);

			UE_LOGF(LogMTFE2EProc, Warning, "FMTFE2EWarmPool: slot %ls died (state=%d claimed=%d): %ls", *Slot.RoleTag.ToString(), static_cast<int32>(Slot.State), Slot.bClaimed ? 1 : 0, *DeathReason);
			if (WireSession.IsValid())
			{
				WireSession->ClearAdvertisedWorker(Slot.RoleTag);

				if (Slot.bClaimed && Slot.WorkerAddr.IsValid())
				{
					WireSession->AbandonPendingOpsForDeadWorker(Slot.WorkerAddr, DeathReason);
				}
			}
			Slots.RemoveAt(SlotIndex);
			return;
		}

		if (Slot.State == EWarmPoolSlotState::Spawning && WireSession.IsValid())
		{
			FMessageAddress Addr;
			if (WireSession->ResolveWorker(Slot.RoleTag, 0.0, Addr))
			{
				Slot.WorkerAddr = Addr;
				Slot.State = EWarmPoolSlotState::Idle;
				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: slot %ls became Idle (boot=%.1fs claimed=%d)", *Slot.RoleTag.ToString(), Now - Slot.SpawnTime, Slot.bClaimed ? 1 : 0);

				TryDispatchPendingConfigure(Slot);
				return;
			}

			// Stdout silence is not death here: the controller's view of worker stdout lags under load while the
			// worker is alive and progressing. Process exit is caught above; the init ceiling bounds a stuck worker.
		}

		if (Slot.State == EWarmPoolSlotState::Resetting && WireSession.IsValid())
		{
			const bool bConfigured = WireSession->IsRoleConfigured(Slot.RoleTag);
			const double SecondsSinceAd = WireSession->SecondsSinceLastAdvertisement(Slot.RoleTag);
			const double LastAdTime = Now - SecondsSinceAd;

			if (LastAdTime > Slot.ResetSentTime && !bConfigured)
			{
				Slot.State = EWarmPoolSlotState::Idle;
				Slot.bConfigureSent = false;
				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: slot %ls Reset complete (%.2fs) - dispatching re-Configure", *Slot.RoleTag.ToString(), Now - Slot.ResetSentTime);

				TryDispatchPendingConfigure(Slot);
				return;
			}

			// WorkerSilentSeconds already carries the debugger scale; -MTF.NoTimeouts/an explicit override still gets its own generous multiple on top, same as before.
			const double ResetReapSeconds = UE::MTF::AreTimeoutsSuppressed() ? WorkerSilentSeconds * 10.0 : WorkerSilentSeconds;
			if (Now - Slot.ResetSentTime > ResetReapSeconds)
			{
				KillSlotForSilentTimeout(SlotIndex, ResetReapSeconds, TEXT("reset timed out after"));
				return;
			}
		}

		if (Slot.State == EWarmPoolSlotState::Disconnecting && WireSession.IsValid())
		{
			const double SecondsSinceAd = WireSession->SecondsSinceLastAdvertisement(Slot.RoleTag);
			const double LastAdTime = Now - SecondsSinceAd;

			// Advance only on a post-disconnect advertisement reporting the game connection gone; the entry cleared at send time reads as disconnected immediately.
			if (LastAdTime > Slot.DisconnectSentTime && !WireSession->IsWorkerGameNetConnected(Slot.RoleTag))
			{
				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: slot %ls left game session (%.2fs)", *Slot.RoleTag.ToString(), Now - Slot.DisconnectSentTime);

				if (ShouldResetOnRecycle(Slot.Lifetime) && WireSession->IsRoleConfigured(Slot.RoleTag))
				{
					WireSession->SendReset(Slot.WorkerAddr);
					WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
					WireSession->ClearWorkerConfigured(Slot.RoleTag);
					Slot.State = EWarmPoolSlotState::Resetting;
					Slot.ResetSentTime = Now;
					return;
				}

				Slot.State = EWarmPoolSlotState::Idle;
				Slot.bConfigureSent = false;
				TryDispatchPendingConfigure(Slot);
				return;
			}

			// WorkerSilentSeconds already carries the debugger scale; -MTF.NoTimeouts/an explicit override still gets its own generous multiple on top, same as before.
			const double LeaveReapSeconds = UE::MTF::AreTimeoutsSuppressed() ? WorkerSilentSeconds * 10.0 : WorkerSilentSeconds;
			if (Now - Slot.DisconnectSentTime > LeaveReapSeconds)
			{
				KillSlotForSilentTimeout(SlotIndex, LeaveReapSeconds, TEXT("session leave timed out after"));
				return;
			}
		}

		// Server's Configure can be held by the clients-out-first gate while the slot idles; retry until the gate clears.
		if (Slot.State == EWarmPoolSlotState::Idle)
		{
			TryDispatchPendingConfigure(Slot);
		}
	}

	void FMTFE2EWarmPool::KillSlotForSilentTimeout(int32 SlotIndex, double WorkerSilentSeconds, const TCHAR* Reason)
	{
		UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: slot %ls %ls %.0fs - removing", *Slots[SlotIndex].RoleTag.ToString(), Reason, WorkerSilentSeconds);

		TerminateSlotAtIndex(SlotIndex);
	}

	void FMTFE2EWarmPool::TerminateSlotAtIndex(int32 SlotIndex)
	{
		FWarmPoolSlot& Slot = Slots[SlotIndex];

		if (Slot.Process.IsValid())
		{
			Slot.Process->Cancel();

			// Cancel is async.
			const double ProcExitDeadlineSec = FPlatformTime::Seconds() + 2.0;
			while (Slot.Process->Update() && FPlatformTime::Seconds() < ProcExitDeadlineSec)
			{
				FPlatformProcess::Sleep(0.01f);
			}

			if (Slot.Process->Update())
			{
				UE_LOGF(LogMTFE2EProc, Warning, "FMTFE2EWarmPool: slot %ls process still alive after Cancel wait - a replacement spawn may collide on its ports", *Slot.RoleTag.ToString());
			}
		}
		else if (ShouldShutdownOnKill(Slot.Lifetime) && WireSession.IsValid())
		{
			// A woken Borrowed worker has no Process; ask it to exit by address or it leaks.
			WireSession->SendShutdown(Slot.WorkerAddr);
		}

		if (WireSession.IsValid())
		{
			// RoleTag-keyed, not guid-scoped.
			bool bRoleTagStillLiveElsewhere = false;

			for (int32 OtherIndex = 0; OtherIndex < Slots.Num(); ++OtherIndex)
			{
				if (OtherIndex != SlotIndex && Slots[OtherIndex].RoleTag == Slot.RoleTag)
				{
					bRoleTagStillLiveElsewhere = true;
					break;
				}
			}

			if (!bRoleTagStillLiveElsewhere)
			{
				// Clear these too or the next claim of this role inherits stale wire state.
				WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
				WireSession->ClearWorkerConfigured(Slot.RoleTag);
			}

			// Park the killed address so a datagram already in flight from the dying process cannot repopulate the role maps after removal.
			WireSession->ClearAdvertisedWorker(Slot.RoleTag, Slot.WorkerAddr);
		}

		Slots.RemoveAt(SlotIndex);
	}

	bool FMTFE2EWarmPool::KillSlot(FName RoleTag, const FGuid& ConfigurationGuid, int32 ExpectedProcessId)
	{
		for (int32 SlotIndex = 0; SlotIndex < Slots.Num(); ++SlotIndex)
		{
			if (Slots[SlotIndex].RoleTag != RoleTag || Slots[SlotIndex].LoadedConfigurationGuid != ConfigurationGuid)
			{
				continue;
			}

			if (ExpectedProcessId != 0 && GetSlotProcessId(Slots[SlotIndex]) != ExpectedProcessId)
			{
				continue;
			}

			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: slot %ls killed by explicit request - removing", *RoleTag.ToString());
			TerminateSlotAtIndex(SlotIndex);
			return true;
		}

		return false;
	}

	void FMTFE2EWarmPool::ClearPendingConfigure()
	{
		PendingConfigureURL.Reset();
		PendingRoleCVarOverrides.Reset();
		PendingRoleInitOps.Reset();
		PendingRoleCleanupOps.Reset();
		PendingConfigureTargetGuid.Invalidate();
		bHasPendingConfigure = false;
		bPendingConfigureWillTravelServer = false;
	}

	void FMTFE2EWarmPool::DropMismatchingGuidSlots(const FGuid& KeepGuid)
	{
		int32 DroppedCount = 0;

		for (int32 SlotIndex = Slots.Num() - 1; SlotIndex >= 0; --SlotIndex)
		{
			FWarmPoolSlot& Slot = Slots[SlotIndex];

			if (Slot.LoadedConfigurationGuid == KeepGuid)
			{
				continue;
			}

			const FMessageAddress KilledAddr = Slot.WorkerAddr;

			if (Slot.Process.IsValid())
			{
				const int32 SlotProcessId = GetSlotProcessId(Slot);
				FProcHandle SlotHandle = Slot.Process->GetProcessHandle();

				Slot.Process->Cancel(true);

				// FMonitoredProcess reports canceled even when its terminate call fails, so gate the wait on the OS process itself; a surviving worker keeps its ports and net identity and wedges the replacement. Bounded so a stuck exit does not hang test setup.
				const double ProcExitDeadlineSec = FPlatformTime::Seconds() + 2.0;
				while (SlotHandle.IsValid() && FPlatformProcess::IsProcRunning(SlotHandle) && FPlatformTime::Seconds() < ProcExitDeadlineSec)
				{
					FPlatformProcess::Sleep(0.01f);
				}

				if (SlotHandle.IsValid() && FPlatformProcess::IsProcRunning(SlotHandle))
				{
					UE_LOGF(LogMTFE2EProc, Warning, "FMTFE2EWarmPool: slot %ls process %d survived Cancel - force-terminating", *Slot.RoleTag.ToString(), SlotProcessId);

					FPlatformProcess::TerminateProc(SlotHandle, /*KillTree=*/true);

					// Termination is async; give it a moment before declaring the port-collision hazard.
					const double ForceKillDeadlineSec = FPlatformTime::Seconds() + 0.5;
					while (FPlatformProcess::IsProcRunning(SlotHandle) && FPlatformTime::Seconds() < ForceKillDeadlineSec)
					{
						FPlatformProcess::Sleep(0.01f);
					}

					if (FPlatformProcess::IsProcRunning(SlotHandle))
					{
						UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: slot %ls process %d still alive after force-terminate - a replacement spawn may collide on its ports", *Slot.RoleTag.ToString(), SlotProcessId);
					}
				}
			}

			if (WireSession.IsValid())
			{
				WireSession->ClearAdvertisedWorker(Slot.RoleTag, KilledAddr);
			}

			Slots.RemoveAt(SlotIndex);
			++DroppedCount;
		}

		if (DroppedCount > 0)
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: dropped %d slot(s) whose guid did not match incoming claim (guid=%ls)", DroppedCount, *KeepGuid.ToString(EGuidFormats::DigitsWithHyphens));
		}
	}

	bool FMTFE2EWarmPool::TryClaim(int32 RequiredServers, int32 RequiredClients, const FGuid& RequiredConfigurationGuid, int32& OutClaimedServers, TArray<bool>& OutClaimedClientIndices)
	{
		OutClaimedServers = 0;
		OutClaimedClientIndices.Init(false, RequiredClients);

		int32 ClaimedClientCount = 0;

		// Drive Spawning -> Idle, Resetting -> Idle, and WorkerSilent timeouts before the topology check. Pool no longer self-ticks; the next TryClaim is the natural pump point between tests.
		ProgressAllSlots();

		// Active backend already bound (TryClaim called from a second backend without a DetachBackend / Release).
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.bInUse)
			{
				UE_LOGF(LogMTFE2EProc, Warning, "FMTFE2EWarmPool: TryClaim refused - pool in use by another backend");
				return false;
			}
		}

		DropMismatchingGuidSlots(RequiredConfigurationGuid);

		// Partial-claim within the requested guid family: claim up to Required per role from matching slots, leave extras unclaimed for the next ClaimAdditionalClient. Caller backfills the gap (RequiredX - OutClaimedX) via fresh-spawn + RetainBackendWorkers.
		int32 SpawningCount = 0;
		int32 ReattachedCount = 0;
		for (FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.State == EWarmPoolSlotState::Failed)
			{
				if (Slot.bClaimed && !Slot.bClaimedAsAdditional)
				{
					Slot.bClaimed = false;
				}

				continue;
			}

			// Resetting/Disconnecting slots stay claimable: skipping them gap-spawns a duplicate process under the same RoleTag, which the RoleTag-keyed wire map cannot disambiguate. A claimed draining slot picks up the pending Configure at Idle.

			if (Slot.LoadedConfigurationGuid != RequiredConfigurationGuid)
			{
				continue;
			}

			const bool bIsServerSlot = (Slot.RoleTag == UE::MTF::E2E::NAME_Server);
			if (bIsServerSlot)
			{
				if (OutClaimedServers >= RequiredServers)
				{
					// Drop excess retained claim so Configure doesn't dispatch to a slot outside this test's topology.
					if (Slot.bClaimed && !Slot.bClaimedAsAdditional)
					{
						Slot.bClaimed = false;
					}
					continue;
				}
				++OutClaimedServers;
			}
			else
			{
				// Resolve the slot's exact role index: a count-based claim maps a non-contiguous warm set (Client0 + Client2) onto the wrong RoleTags downstream.
				int32 RequiredClientIndex = INDEX_NONE;
				for (int32 CandidateIndex = 0; CandidateIndex < RequiredClients; ++CandidateIndex)
				{
					if (Slot.RoleTag == UE::MTF::E2E::ClientRoleName(CandidateIndex))
					{
						RequiredClientIndex = CandidateIndex;
						break;
					}
				}

				if (RequiredClientIndex == INDEX_NONE || OutClaimedClientIndices[RequiredClientIndex])
				{
					// A prior suite's client outside this topology must also leave the session: once un-claimed nothing downstream evicts its connection, and a lingering server-side connection breaks every session-membership count this suite's tests assert.
					if (WireSession.IsValid() && Slot.WorkerAddr.IsValid() && WireSession->IsWorkerGameNetConnected(Slot.RoleTag))
					{
						WireSession->SendDisconnectFromServer(Slot.WorkerAddr);
						WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
						Slot.State = EWarmPoolSlotState::Disconnecting;
						Slot.DisconnectSentTime = FPlatformTime::Seconds();
						UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: TryClaim: slot %ls outside the new topology - leaving game session", *Slot.RoleTag.ToString());
					}

					if (Slot.bClaimed && !Slot.bClaimedAsAdditional)
					{
						Slot.bClaimed = false;
					}

					continue;
				}

				OutClaimedClientIndices[RequiredClientIndex] = true;
				++ClaimedClientCount;
			}

			if (Slot.bClaimed)
			{
				++ReattachedCount;
			}
			else
			{
				Slot.bClaimed = true;
			}
			Slot.bInUse = true;

			if (Slot.State == EWarmPoolSlotState::Spawning)
			{
				++SpawningCount;
			}
		}

		const int32 ClaimedTotal = OutClaimedServers + ClaimedClientCount;
		const int32 GapServers = RequiredServers - OutClaimedServers;
		const int32 GapClients = RequiredClients - ClaimedClientCount;

		if (ReattachedCount > 0)
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: TryClaim: %d slot(s) warm re-attach from prior test (%d still spawning), %dS+%dC to fresh-spawn, guid=%ls", ReattachedCount, SpawningCount, GapServers, GapClients, *RequiredConfigurationGuid.ToString(EGuidFormats::DigitsWithHyphens));
		}
		else
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: TryClaim: %d slot(s) claimed fresh (%d still spawning), %dS+%dC to fresh-spawn, guid=%ls", ClaimedTotal, SpawningCount, GapServers, GapClients, *RequiredConfigurationGuid.ToString(EGuidFormats::DigitsWithHyphens));
		}

		return true;
	}

	bool FMTFE2EWarmPool::AdoptAdvertisedWorker(FName RoleTag, const FMessageAddress& WorkerAddr, EWorkerLifetime Lifetime, const FGuid& ConfigurationGuid)
	{
		return InsertAdoptedSlot(RoleTag, WorkerAddr, Lifetime, ConfigurationGuid);
	}

	bool FMTFE2EWarmPool::InsertAdoptedSlot(FName RoleTag, const FMessageAddress& WorkerAddr, EWorkerLifetime Lifetime, const FGuid& ConfigurationGuid)
	{
		FWarmPoolSlot Slot;
		Slot.RoleTag = RoleTag;
		Slot.WorkerAddr = WorkerAddr;
		Slot.State = EWarmPoolSlotState::Idle;
		Slot.Lifetime = Lifetime;
		Slot.LoadedConfigurationGuid = ConfigurationGuid;

		Slots.Add(MoveTemp(Slot));
		return true;
	}

	bool FMTFE2EWarmPool::ClaimAdoptedSlot(FName RoleTag, const FGuid& ConfigurationGuid)
	{
		for (FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag != RoleTag || Slot.LoadedConfigurationGuid != ConfigurationGuid)
			{
				continue;
			}

			// Bind only the adopted (Borrowed/Foreign) slot; an unclaimed pre-spawned Owned slot under the same role belongs to the normal-claim path.
			if (Slot.bInUse || Slot.State == EWarmPoolSlotState::Failed || Slot.Lifetime == EWorkerLifetime::Owned)
			{
				continue;
			}

			Slot.bClaimed = true;
			Slot.bInUse = true;
			return true;
		}

		return false;
	}

	void FMTFE2EWarmPool::BroadcastBootstrap(const TMap<FGuid, FName>& InstanceRoles)
	{
		if (!WireSession.IsValid())
		{
			return;
		}

		TArray<FString> Companions;
		for (const FModularTestUnresolvedPluginRef& Ref : UE::MTF::GetActiveTestCompanionPlugins())
		{
			Companions.Add(Ref.ToString());
		}
		WireSession->BroadcastWorkerBootstrap(SessionGuid, Companions, InstanceRoles);

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: broadcast worker bootstrap (session=%ls companions=%d roles=%d)", *SessionGuid.ToString(EGuidFormats::Digits), Companions.Num(), InstanceRoles.Num());
	}

	void FMTFE2EWarmPool::RequestWorkerCensus(bool bResetDiscovered)
	{
		if (WireSession.IsValid())
		{
			WireSession->RequestWorkerCensus(bResetDiscovered);
		}
	}

	TArray<FMTFDiscoveredWorker> FMTFE2EWarmPool::GetDiscoveredWorkers() const
	{
		return WireSession.IsValid() ? WireSession->GetDiscoveredWorkers() : TArray<FMTFDiscoveredWorker>();
	}

	bool FMTFE2EWarmPool::HasWorkerAdvertised(FName RoleTag) const
	{
		return WireSession.IsValid() && WireSession->HasWorkerAdvertised(RoleTag);
	}

	bool FMTFE2EWarmPool::GetAdvertisedWorkerAddress(FName RoleTag, FMessageAddress& OutAddress)
	{
		return WireSession.IsValid() && WireSession->ResolveWorker(RoleTag, 0.0, OutAddress);
	}

	void FMTFE2EWarmPool::ClearWorkerAdvertisement(FName RoleTag)
	{
		if (WireSession.IsValid())
		{
			WireSession->ClearAdvertisedWorker(RoleTag);
		}
	}

	void FMTFE2EWarmPool::RecordWireSend(FName Kind, const FMessageAddress& Target)
	{
#if !UE_BUILD_SHIPPING
		WireSendLog.Add(FMTFWireSendRecord{ Kind, Target });
#endif
	}

#if !UE_BUILD_SHIPPING
	void FMTFE2EWarmPool::SetRoleConfiguredForTest(FName RoleTag, bool bConfigured)
	{
		if (WireSession.IsValid())
		{
			WireSession->SetRoleConfiguredForTest(RoleTag, bConfigured);
		}
	}

	bool FMTFE2EWarmPool::IsRoleConfiguredForTest(FName RoleTag) const
	{
		return WireSession.IsValid() && WireSession->IsRoleConfigured(RoleTag);
	}

	void FMTFE2EWarmPool::SetRoleGameNetConnectedForTest(FName RoleTag, bool bConnected)
	{
		if (WireSession.IsValid())
		{
			WireSession->SetRoleGameNetConnectedForTest(RoleTag, bConnected);
		}
	}

	void FMTFE2EWarmPool::MarkRoleAdvertisedForTest(FName RoleTag)
	{
		if (WireSession.IsValid())
		{
			WireSession->MarkRoleAdvertisedForTest(RoleTag);
		}
	}
#endif

	bool FMTFE2EWarmPool::TryGetSlotLifetime(FName RoleTag, EWorkerLifetime& OutLifetime) const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag == RoleTag)
			{
				OutLifetime = Slot.Lifetime;
				return true;
			}
		}

		return false;
	}

	bool FMTFE2EWarmPool::ClaimAdditionalClient(int32 ReservedIdx, FMessageAddress& OutAddress, FName& OutRoleTag)
	{
		return ClaimAdditionalClient(ReservedIdx, FMTFOpInvocation{}, FMTFOpInvocation{}, OutAddress, OutRoleTag);
	}

	bool FMTFE2EWarmPool::ClaimAdditionalClient(int32 ReservedIdx, const FMTFOpInvocation& InitOp, const FMTFOpInvocation& CleanupOp, FMessageAddress& OutAddress, FName& OutRoleTag)
	{
		OutAddress = FMessageAddress();
		OutRoleTag = NAME_None;

		if (!WireSession.IsValid())
		{
			UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: ClaimAdditionalClient called without wire session");
			return false;
		}

		const FName TargetRoleTag = UE::MTF::E2E::ClientRoleName(ReservedIdx);

		for (FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag != TargetRoleTag)
			{
				continue;
			}

			if (Slot.bInUse || Slot.State == EWarmPoolSlotState::Resetting || Slot.State == EWarmPoolSlotState::Disconnecting || Slot.State == EWarmPoolSlotState::Failed)
			{
				UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: ClaimAdditionalClient - slot %ls exists but not reusable (bInUse=%d state=%d)", *TargetRoleTag.ToString(), Slot.bInUse ? 1 : 0, static_cast<int32>(Slot.State));
				return false;
			}

			Slot.bClaimed = true;
			Slot.bInUse = true;
			Slot.bClaimedAsAdditional = true;
			Slot.PendingInitOp = InitOp;
			Slot.PendingCleanupOp = CleanupOp;

			OutAddress = Slot.WorkerAddr;
			OutRoleTag = Slot.RoleTag;

			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: ClaimAdditionalClient reused slot %ls (state=%d addr-resolved=%d initOp=%llu cleanupOp=%llu)", *Slot.RoleTag.ToString(), static_cast<int32>(Slot.State), Slot.WorkerAddr.IsValid() ? 1 : 0, static_cast<uint64>(InitOp.OpHash), static_cast<uint64>(CleanupOp.OpHash));

			if (bHasPendingConfigure && Slot.State == EWarmPoolSlotState::Idle && !Slot.bConfigureSent)
			{
				// Worker carries bConfigured=true from the prior claim's Configure; Reset clears that so the new InitOp Configure is not silently dropped by HandleConfigure's already-configured guard. Foreign workers are never reset; they re-Configure in place.
				if (ShouldResetOnRecycle(Slot.Lifetime) && WireSession.IsValid() && WireSession->IsRoleConfigured(Slot.RoleTag))
				{
					WireSession->SendReset(Slot.WorkerAddr);
					WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
					WireSession->ClearWorkerConfigured(Slot.RoleTag);
					Slot.State = EWarmPoolSlotState::Resetting;
					Slot.ResetSentTime = FPlatformTime::Seconds();
					UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: ClaimAdditionalClient: slot %ls still Configured from prior test - sending Reset before re-Configure", *Slot.RoleTag.ToString());
				}
				else
				{
					DispatchConfigureToSlot(Slot);
				}
			}
			return true;
		}

		const FString WorkerExe = UE::MTF::E2E::GetWorkerExecutable(TargetRoleTag);
		const FString Cmdline = UE::MTF::E2E::BuildOnDemandClientCmdline(ReservedIdx, SessionGuid);

		FWarmPoolSlot NewSlot;
		NewSlot.RoleTag = TargetRoleTag;
		NewSlot.SpawnTime = FPlatformTime::Seconds();
		NewSlot.LoadedConfigurationGuid = PendingConfigureTargetGuid;
		NewSlot.Process = MakeUnique<FMonitoredProcess>(WorkerExe, Cmdline, /*bHidden=*/true, /*bCreatePipes=*/true);

		if (!NewSlot.Process->Launch())
		{
			UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: ClaimAdditionalClient launch failed for %ls (exe='%ls')", *TargetRoleTag.ToString(), *WorkerExe);
			return false;
		}

		NewSlot.State = EWarmPoolSlotState::Spawning;
		NewSlot.bClaimed = true;
		NewSlot.bInUse = true;
		NewSlot.bClaimedAsAdditional = true;
		NewSlot.PendingInitOp = InitOp;
		NewSlot.PendingCleanupOp = CleanupOp;

		OutRoleTag = TargetRoleTag;
		Slots.Add(MoveTemp(NewSlot));

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: ClaimAdditionalClient spawned new slot %ls cmdline='%ls'", *TargetRoleTag.ToString(), *Cmdline);
		return true;
	}

	void FMTFE2EWarmPool::DropAdditionalSlot_GameThreadOnly(int32 SlotIndex)
	{
		FWarmPoolSlot& Slot = Slots[SlotIndex];
		const FName SlotRoleTag = Slot.RoleTag;

		if (WireSession.IsValid() && Slot.State != EWarmPoolSlotState::Spawning && Slot.WorkerAddr.IsValid())
		{
			WireSession->SendDisconnectFromServer(Slot.WorkerAddr);
		}

		if (WireSession.IsValid())
		{
			WireSession->ClearAdvertisedWorker(SlotRoleTag);
		}

		if (Slot.Process.IsValid())
		{
			Slot.Process->Cancel();
		}

		Slots.RemoveAt(SlotIndex);

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: DropAdditionalSlot %ls - sent Disconnect + cancelled process + removed slot", *SlotRoleTag.ToString());
	}

	void FMTFE2EWarmPool::PreSpawnAdditionalClient(int32 ReservedIdx)
	{
		const FName TargetRoleTag = UE::MTF::E2E::ClientRoleName(ReservedIdx);

		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag == TargetRoleTag)
			{
				return;
			}
		}

		const FString WorkerExe = UE::MTF::E2E::GetWorkerExecutable(TargetRoleTag);
		const FString Cmdline = UE::MTF::E2E::BuildOnDemandClientCmdline(ReservedIdx, SessionGuid);

		FWarmPoolSlot NewSlot;
		NewSlot.RoleTag = TargetRoleTag;
		NewSlot.SpawnTime = FPlatformTime::Seconds();
		NewSlot.LoadedConfigurationGuid = PendingConfigureTargetGuid;
		NewSlot.Process = MakeUnique<FMonitoredProcess>(WorkerExe, Cmdline, /*bHidden=*/true, /*bCreatePipes=*/true);

		if (!NewSlot.Process->Launch())
		{
			UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: PreSpawnAdditionalClient launch failed for %ls (exe='%ls')", *TargetRoleTag.ToString(), *WorkerExe);
			return;
		}

		NewSlot.State = EWarmPoolSlotState::Spawning;
		Slots.Add(MoveTemp(NewSlot));

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: pre-spawned additional client slot %ls", *TargetRoleTag.ToString());
	}

	void FMTFE2EWarmPool::AbandonAdditionalClientSlot(FName RoleTag)
	{
		for (FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag != RoleTag)
			{
				continue;
			}

			if (!Slot.bClaimed)
			{
				UE_LOGF(LogMTFE2EProc, Warning, "FMTFE2EWarmPool: AbandonAdditionalClientSlot - %ls already unclaimed", *RoleTag.ToString());
				return;
			}

			// A retained JIP client must actually leave the session: a kept connection reads as a false instant-connect against the next test's session.
			if (WireSession.IsValid() && Slot.WorkerAddr.IsValid() && WireSession->IsWorkerGameNetConnected(Slot.RoleTag))
			{
				WireSession->SendDisconnectFromServer(Slot.WorkerAddr);
				WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
				Slot.State = EWarmPoolSlotState::Disconnecting;
				Slot.DisconnectSentTime = FPlatformTime::Seconds();
			}

			Slot.bClaimed = false;
			Slot.bClaimedAsAdditional = false;
			Slot.bInUse = false;
			Slot.bConfigureSent = false;
			Slot.PendingInitOp = FMTFOpInvocation{};
			Slot.PendingCleanupOp = FMTFOpInvocation{};

			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: AbandonAdditionalClientSlot - %ls warm-retained for re-claim", *RoleTag.ToString());
			return;
		}
	}

	void FMTFE2EWarmPool::ReleaseAdditionalClientSlots()
	{
		int32 ReleasedCount = 0;
		for (FWarmPoolSlot& Slot : Slots)
		{
			if (!Slot.bClaimedAsAdditional || !Slot.bInUse)
			{
				continue;
			}

			// A retained JIP client must actually leave the session: a kept connection reads as a false instant-connect against the next test's session.
			if (WireSession.IsValid() && Slot.WorkerAddr.IsValid() && WireSession->IsWorkerGameNetConnected(Slot.RoleTag))
			{
				WireSession->SendDisconnectFromServer(Slot.WorkerAddr);
				WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
				Slot.State = EWarmPoolSlotState::Disconnecting;
				Slot.DisconnectSentTime = FPlatformTime::Seconds();
			}

			Slot.bClaimed = false;
			Slot.bClaimedAsAdditional = false;
			Slot.bInUse = false;
			Slot.bConfigureSent = false;
			Slot.PendingInitOp = FMTFOpInvocation{};
			Slot.PendingCleanupOp = FMTFOpInvocation{};

			++ReleasedCount;
		}

		if (ReleasedCount > 0)
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: ReleaseAdditionalClientSlots - %d slot(s) warm-retained for re-claim", ReleasedCount);
		}
	}

	void FMTFE2EWarmPool::Configure(const FGuid& TargetConfigurationGuid, const FString& ServerMapURL, const TMap<FName, TMap<FString, FString>>& RoleCVarOverrides)
	{
		const TMap<FName, FMTFOpInvocation> EmptyOps;
		Configure(TargetConfigurationGuid, ServerMapURL, RoleCVarOverrides, EmptyOps, EmptyOps);
	}

	bool FMTFE2EWarmPool::WillServerTravelForConfigure(const FString& ServerMapURL) const
	{
		UE::MTF::E2E::FMTFServerTravelPredictionInputs Inputs;
		Inputs.bHasWireSession = WireSession.IsValid();

		if (WireSession.IsValid())
		{
			Inputs.bSessionEmptied = WireSession->IsServerSessionEmptied(UE::MTF::E2E::NAME_Server);
			Inputs.SecondsSinceAdvertisement = WireSession->SecondsSinceLastAdvertisement(UE::MTF::E2E::NAME_Server);
			Inputs.bSettled = WireSession->IsRoleSettled(UE::MTF::E2E::NAME_Server);
			Inputs.bHasCurrentWorld = WireSession->TryGetWorkerCurrentWorld(UE::MTF::E2E::NAME_Server, Inputs.CurrentMapName, Inputs.CurrentGameModePath);
		}

		// Predict from Configure's arming condition; the armed flag also catches a Configure landing while a prior Reset is in flight.
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.RoleTag != UE::MTF::E2E::NAME_Server || !Slot.bClaimed)
			{
				continue;
			}

			const bool bResetWillRecycle = ShouldResetOnRecycle(Slot.Lifetime) && WireSession.IsValid() && WireSession->IsRoleConfigured(Slot.RoleTag);

			Inputs.bRecycleSessionInPlace = Slot.bRecycleSessionOnConfigure || bResetWillRecycle;
			break;
		}

		return UE::MTF::E2E::WillServerTravelForConfigure(Inputs, ServerMapURL);
	}

	FString FMTFE2EWarmPool::BuildPendingConfigSignatureForSlot(const FWarmPoolSlot& Slot) const
	{
		const FString MapURL = (Slot.RoleTag == UE::MTF::E2E::NAME_Server) ? PendingConfigureURL : FString();

		TArray<FString> CVarLines;
		if (const TMap<FString, FString>* CVarOverridesForRole = PendingRoleCVarOverrides.Find(Slot.RoleTag))
		{
			for (const TPair<FString, FString>& Pair : *CVarOverridesForRole)
			{
				CVarLines.Add(Pair.Key + TEXT("=") + Pair.Value);
			}
		}
		CVarLines.Sort();

		TArray<FString> CompanionPlugins;
		for (const FModularTestUnresolvedPluginRef& Ref : UE::MTF::GetActiveTestCompanionPlugins())
		{
			CompanionPlugins.Add(Ref.ToString());
		}
		CompanionPlugins.Sort();

		const FMTFOpInvocation* PerRoleInitOp = PendingRoleInitOps.Find(Slot.RoleTag);
		const FMTFOpInvocation* PerRoleCleanupOp = PendingRoleCleanupOps.Find(Slot.RoleTag);
		const FMTFOpInvocation& InitOp = Slot.PendingInitOp.IsSet() ? Slot.PendingInitOp : (PerRoleInitOp != nullptr ? *PerRoleInitOp : FMTFOpInvocation{});
		const FMTFOpInvocation& CleanupOp = Slot.PendingCleanupOp.IsSet() ? Slot.PendingCleanupOp : (PerRoleCleanupOp != nullptr ? *PerRoleCleanupOp : FMTFOpInvocation{});

		return FString::Printf(TEXT("%ls|%ls|%ls|%ls|%llu|%llu"), *PendingConfigureTargetGuid.ToString(EGuidFormats::Digits), *MapURL, *FString::Join(CVarLines, TEXT(";")), *FString::Join(CompanionPlugins, TEXT(",")), static_cast<uint64>(InitOp.OpHash), static_cast<uint64>(CleanupOp.OpHash));
	}

	bool FMTFE2EWarmPool::CanElidePendingConfigure() const
	{
		if (!WireSession.IsValid())
		{
			return false;
		}

		int32 MatchingSlots = 0;

		for (const FWarmPoolSlot& Slot : Slots)
		{
			// A draining slot's disconnect is still in flight - even unclaimed, only a full Reset+travel flushes it from the server session.
			if (Slot.State == EWarmPoolSlotState::Disconnecting || Slot.State == EWarmPoolSlotState::Resetting)
			{
				return false;
			}

			if (!Slot.bClaimed || Slot.bClaimedAsAdditional || Slot.LoadedConfigurationGuid != PendingConfigureTargetGuid)
			{
				continue;
			}

			if (Slot.State != EWarmPoolSlotState::Idle || Slot.bConfigureSent || !Slot.bHasEverConfigured)
			{
				return false;
			}

			if (!WireSession->IsRoleConfigured(Slot.RoleTag) || !WireSession->IsRoleSettled(Slot.RoleTag))
			{
				return false;
			}

			// A stale advertisement could hide a worker that already lost the state we are about to reuse.
			constexpr double FreshAdvertisementSeconds = 2.0;
			if (WireSession->SecondsSinceLastAdvertisement(Slot.RoleTag) > FreshAdvertisementSeconds)
			{
				return false;
			}

			if (Slot.RoleTag == UE::MTF::E2E::NAME_Server)
			{
				if (WireSession->IsServerSessionEmptied(UE::MTF::E2E::NAME_Server))
				{
					return false;
				}
			}
			else if (!WireSession->IsWorkerGameNetConnected(Slot.RoleTag))
			{
				return false;
			}

			// Ops cannot elide: InitOp dispatch and CleanupOp arming both live inside HandleConfigure.
			const FMTFOpInvocation* PerRoleInitOp = PendingRoleInitOps.Find(Slot.RoleTag);
			const FMTFOpInvocation* PerRoleCleanupOp = PendingRoleCleanupOps.Find(Slot.RoleTag);
			if (Slot.PendingInitOp.IsSet() || Slot.PendingCleanupOp.IsSet() || (PerRoleInitOp != nullptr && PerRoleInitOp->IsSet()) || (PerRoleCleanupOp != nullptr && PerRoleCleanupOp->IsSet()))
			{
				return false;
			}

			if (Slot.LastAppliedConfigSignature.IsEmpty() || BuildPendingConfigSignatureForSlot(Slot) != Slot.LastAppliedConfigSignature)
			{
				return false;
			}

			++MatchingSlots;
		}

		return MatchingSlots > 0;
	}

	void FMTFE2EWarmPool::SetNextConfigureMayElide(bool bIncomingSuiteAllows)
	{
		bNextConfigureMayElide = bIncomingSuiteAllows;
	}

	int32 FMTFE2EWarmPool::GetElidedConfigureCount() const
	{
		return ElidedConfigureCount;
	}

	void FMTFE2EWarmPool::Configure(const FGuid& TargetConfigurationGuid, const FString& ServerMapURL, const TMap<FName, TMap<FString, FString>>& RoleCVarOverrides, const TMap<FName, FMTFOpInvocation>& RoleInitOps, const TMap<FName, FMTFOpInvocation>& RoleCleanupOps)
	{
		if (!WireSession.IsValid())
		{
			UE_LOGF(LogMTFE2EProc, Error, "FMTFE2EWarmPool: Configure called without wire session");
			return;
		}

		PendingConfigureURL = ServerMapURL;
		PendingRoleCVarOverrides = RoleCVarOverrides;
		PendingRoleInitOps = RoleInitOps;
		PendingRoleCleanupOps = RoleCleanupOps;
		PendingConfigureTargetGuid = TargetConfigurationGuid;
		bHasPendingConfigure = true;

		// Both suites must tolerate the shared boundary: the departing suite recorded its consent at DetachBackend, the incoming one armed the one-shot before this call.
		const bool bMayElide = bNextConfigureMayElide && bPrevSuiteAllowedSharedBoundary;
		bNextConfigureMayElide = false;

		if (bMayElide && CanElidePendingConfigure())
		{
			int32 ElidedSlots = 0;

			for (FWarmPoolSlot& Slot : Slots)
			{
				if (Slot.bClaimed && !Slot.bClaimedAsAdditional && Slot.LoadedConfigurationGuid == PendingConfigureTargetGuid)
				{
					Slot.bConfigureSent = true;
					++ElidedSlots;
				}
			}

			bPendingConfigureWillTravelServer = false;
			++ElidedConfigureCount;

			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: suite boundary elided (shared env) - %d slot(s) keep their configured world", ElidedSlots);
			return;
		}

		// Snapshot the travel prediction before taking any client out: recomputing at dispatch would read the now-emptying session and flip the decision mid-sequence.
		bPendingConfigureWillTravelServer = WillServerTravelForConfigure(PendingConfigureURL);

		if (!PendingConfigureURL.IsEmpty() && !bPendingConfigureWillTravelServer)
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: Configure predicts same-map skip - clients stay connected");
		}

		for (FWarmPoolSlot& Slot : Slots)
		{
			if (!Slot.bClaimed || Slot.State != EWarmPoolSlotState::Idle || Slot.bConfigureSent)
			{
				continue;
			}

			if (Slot.LoadedConfigurationGuid != TargetConfigurationGuid)
			{
				continue;
			}

			if (bPendingConfigureWillTravelServer && Slot.RoleTag != UE::MTF::E2E::NAME_Server && WireSession->IsWorkerGameNetConnected(Slot.RoleTag))
			{
				WireSession->SendDisconnectFromServer(Slot.WorkerAddr);
				WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
				Slot.State = EWarmPoolSlotState::Disconnecting;
				Slot.DisconnectSentTime = FPlatformTime::Seconds();
				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: slot %ls leaving game session before server travel", *Slot.RoleTag.ToString());
				continue;
			}

			// Slot carries bConfigured=true from a previous backend's Configure - Reset clears worker caches so the next Configure flows through HandleConfigure's bConfigured guard. Reset does NOT touch the NetDriver, so the existing client-server connection survives. Foreign workers are never reset; they re-Configure in place.
			if (ShouldResetOnRecycle(Slot.Lifetime) && WireSession->IsRoleConfigured(Slot.RoleTag))
			{
				WireSession->SendReset(Slot.WorkerAddr);
				WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
				WireSession->ClearWorkerConfigured(Slot.RoleTag);
				Slot.State = EWarmPoolSlotState::Resetting;
				Slot.ResetSentTime = FPlatformTime::Seconds();
				// Server only: a recycle travel refreshes its GameSession + beacon host; clients have neither, so they re-Configure without one.
				Slot.bRecycleSessionOnConfigure = (Slot.RoleTag == UE::MTF::E2E::NAME_Server);
				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: slot %ls still Configured from prior test - sending Reset before re-Configure", *Slot.RoleTag.ToString());
				continue;
			}

			TryDispatchPendingConfigure(Slot);
		}
	}

	void FMTFE2EWarmPool::TryDispatchPendingConfigure(FWarmPoolSlot& Slot)
	{
		if (!bHasPendingConfigure || Slot.bConfigureSent || !Slot.bClaimed || Slot.State != EWarmPoolSlotState::Idle)
		{
			return;
		}

		// The pending Configure belongs to one guid family; additional-client slots are claimed per-slot by the active backend and exempt.
		if (!Slot.bClaimedAsAdditional && Slot.LoadedConfigurationGuid != PendingConfigureTargetGuid)
		{
			return;
		}

		if (Slot.RoleTag == UE::MTF::E2E::NAME_Server && bPendingConfigureWillTravelServer && !AreClientsClearOfSession())
		{
			return;
		}

		// Hold a traveling first Configure until the fresh boot settles - a travel queued into the boot load can wedge the loader. Recycled worlds dispatch immediately; their travel is the cure.
		if (Slot.RoleTag == UE::MTF::E2E::NAME_Server && !Slot.bHasEverConfigured && WireSession.IsValid() && !WireSession->IsRoleSettled(UE::MTF::E2E::NAME_Server))
		{
			UE::MTF::E2E::FMTFServerTravelPredictionInputs SettledInputs;
			SettledInputs.bHasWireSession = true;
			SettledInputs.bSessionEmptied = WireSession->IsServerSessionEmptied(UE::MTF::E2E::NAME_Server);
			SettledInputs.SecondsSinceAdvertisement = WireSession->SecondsSinceLastAdvertisement(UE::MTF::E2E::NAME_Server);
			SettledInputs.bSettled = true;
			SettledInputs.bHasCurrentWorld = WireSession->TryGetWorkerCurrentWorld(UE::MTF::E2E::NAME_Server, SettledInputs.CurrentMapName, SettledInputs.CurrentGameModePath);

			if (UE::MTF::E2E::WillServerTravelForConfigure(SettledInputs, PendingConfigureURL))
			{
				if (!Slot.bLoggedConfigureHold)
				{
					Slot.bLoggedConfigureHold = true;
					UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: holding Configure for slot %ls until the fresh boot settles - dispatching now would queue a travel into the boot's plugin load", *Slot.RoleTag.ToString());
				}

				return;
			}
		}

		DispatchConfigureToSlot(Slot);
	}

	bool FMTFE2EWarmPool::AreClientsClearOfSession() const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (!Slot.bClaimed || Slot.RoleTag == UE::MTF::E2E::NAME_Server)
			{
				continue;
			}

			if (Slot.State == EWarmPoolSlotState::Disconnecting)
			{
				return false;
			}

			if (WireSession.IsValid() && WireSession->IsWorkerGameNetConnected(Slot.RoleTag))
			{
				return false;
			}
		}

		return true;
	}

	void FMTFE2EWarmPool::DispatchConfigureToSlot(FWarmPoolSlot& Slot)
	{
		TArray<FString> CompanionPlugins;
		for (const FModularTestUnresolvedPluginRef& Ref : UE::MTF::GetActiveTestCompanionPlugins())
		{
			CompanionPlugins.Add(Ref.ToString());
		}

		const FString MapURL = (Slot.RoleTag == UE::MTF::E2E::NAME_Server) ? PendingConfigureURL : FString();

		const TMap<FString, FString>* CVarOverridesForRole = PendingRoleCVarOverrides.Find(Slot.RoleTag);
		const TMap<FString, FString> EmptyOverrides;
		const TMap<FString, FString>& CVarOverrides = CVarOverridesForRole != nullptr ? *CVarOverridesForRole : EmptyOverrides;

		// Per-slot pending ops (set by ClaimAdditionalClient for JIP) take precedence over the per-role Configure-time map.
		const FMTFOpInvocation* PerRoleInitOp = PendingRoleInitOps.Find(Slot.RoleTag);
		const FMTFOpInvocation* PerRoleCleanupOp = PendingRoleCleanupOps.Find(Slot.RoleTag);

		const FMTFOpInvocation& InitOp = Slot.PendingInitOp.IsSet() ? Slot.PendingInitOp : (PerRoleInitOp != nullptr ? *PerRoleInitOp : FMTFOpInvocation{});
		const FMTFOpInvocation& CleanupOp = Slot.PendingCleanupOp.IsSet() ? Slot.PendingCleanupOp : (PerRoleCleanupOp != nullptr ? *PerRoleCleanupOp : FMTFOpInvocation{});

		const bool bRecycleSessionInPlace = Slot.bRecycleSessionOnConfigure && !MapURL.IsEmpty();

		// Clear any prior suite's content-unavailable verdict so a reused slot is not skipped before the worker re-probes for this Configure.
		WireSession->ClearWorkerContentUnavailable(Slot.RoleTag);

		WireSession->SendConfigure(Slot.WorkerAddr, MapURL, CompanionPlugins, CVarOverrides, InitOp, CleanupOp, bRecycleSessionInPlace);
		RecordWireSend(TEXT("Configure"), Slot.WorkerAddr);
		Slot.LastAppliedConfigSignature = BuildPendingConfigSignatureForSlot(Slot);
		Slot.bConfigureSent = true;
		Slot.bHasEverConfigured = true;
		Slot.bRecycleSessionOnConfigure = false;

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: sent Configure to slot %ls (MapURL='%ls', companions=%d, cvars=%d, initOp=%llu, cleanupOp=%llu, recycle=%d)", *Slot.RoleTag.ToString(), *MapURL, CompanionPlugins.Num(), CVarOverrides.Num(), static_cast<uint64>(InitOp.OpHash), static_cast<uint64>(CleanupOp.OpHash), bRecycleSessionInPlace ? 1 : 0);
	}

	void FMTFE2EWarmPool::DetachBackend(bool bSuiteAllowsSharedEnvBoundary)
	{
		bPrevSuiteAllowedSharedBoundary = bSuiteAllowsSharedEnvBoundary;

		int32 DetachedCount = 0;

		for (FWarmPoolSlot& Slot : Slots)
		{
			if (!Slot.bInUse)
			{
				continue;
			}

			Slot.bInUse = false;
			Slot.bConfigureSent = false;
			Slot.PendingInitOp = FMTFOpInvocation{};
			Slot.PendingCleanupOp = FMTFOpInvocation{};

			// Additional-client slots un-claim on detach so ProgressSlotImpl does not auto-dispatch a stale-InitOp Configure between Its; next RequestAdditionalClient re-claims with fresh ops.
			if (Slot.bClaimedAsAdditional)
			{
				Slot.bClaimed = false;
				Slot.bClaimedAsAdditional = false;
			}

			++DetachedCount;
		}

		ClearPendingConfigure();

		if (DetachedCount > 0)
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: DetachBackend: %d slot(s) kept warm for next test's TryClaim", DetachedCount);
		}
	}

	void FMTFE2EWarmPool::RetainBackendWorkers(
		const FGuid& SuiteConfigGuid,
		TUniquePtr<FMonitoredProcess> ServerProc,
		const FMessageAddress& ServerAddr,
		TArray<TUniquePtr<FMonitoredProcess>> ClientProcs,
		const TArray<FMessageAddress>& ClientAddrs)
	{
		const double Now = FPlatformTime::Seconds();

		auto AppendSlot = [this, &SuiteConfigGuid, Now](FName RoleTag, TUniquePtr<FMonitoredProcess> Process, const FMessageAddress& WorkerAddr) -> bool
		{
			// Dead proc never enters the pool: the next TryClaim would re-claim a corpse and ProgressSlotImpl would only notice on the next tick, cascading the failure into the next test.
			if (!Process->Update())
			{
				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: RetainBackendWorkers dropping dead %ls slot (exit code %d)", *RoleTag.ToString(), Process->GetReturnCode());
				return false;
			}

			// A same-role slot lingers here when it was mid-Reset at claim time and the backend gap-spawned past it; keeping both would strand the older process on its ports.
			bool bBlockedByInUseDuplicate = false;

			for (int32 SlotIndex = Slots.Num() - 1; SlotIndex >= 0; --SlotIndex)
			{
				FWarmPoolSlot& Existing = Slots[SlotIndex];

				if (Existing.RoleTag != RoleTag || Existing.LoadedConfigurationGuid != SuiteConfigGuid)
				{
					continue;
				}

				if (Existing.bInUse)
				{
					// A live backend owns this slot.
					bBlockedByInUseDuplicate = true;
					continue;
				}

				UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: RetainBackendWorkers replacing leftover %ls slot (state=%d) with the test's worker", *Existing.RoleTag.ToString(), static_cast<int32>(Existing.State));

				if (Existing.Process.IsValid())
				{
					Existing.Process->Cancel(true);
				}

				if (WireSession.IsValid())
				{
					WireSession->RejectKilledWorker(Existing.RoleTag, Existing.WorkerAddr);
				}

				Slots.RemoveAt(SlotIndex);
			}

			if (bBlockedByInUseDuplicate)
			{
				UE_LOGF(LogMTFE2EProc, Warning, "FMTFE2EWarmPool: RetainBackendWorkers dropping %ls - an in-use slot already holds this role+guid identity", *RoleTag.ToString());
				Process->Cancel(true);
				return false;
			}

			FWarmPoolSlot Slot;
			Slot.RoleTag = RoleTag;
			// Not heartbeat-wired: retained slots enter Idle and never re-enter Spawning, the only state that reads LastStdoutTime.
			Slot.Process = MoveTemp(Process);
			Slot.WorkerAddr = WorkerAddr;
			Slot.State = EWarmPoolSlotState::Idle;
			Slot.SpawnTime = Now;
			Slot.LoadedConfigurationGuid = SuiteConfigGuid;
			// A retained worker ran a full test; holding its next travel-Configure on settled would deadlock a world that only a travel can cure.
			Slot.bHasEverConfigured = true;

			Slots.Add(MoveTemp(Slot));
			return true;
		};

		int32 RetainedCount = 0;

		if (ServerProc.IsValid())
		{
			if (AppendSlot(UE::MTF::E2E::NAME_Server, MoveTemp(ServerProc), ServerAddr))
			{
				++RetainedCount;
			}
		}

		const int32 NumClients = ClientProcs.Num();
		for (int32 ClientIndex = 0; ClientIndex < NumClients; ++ClientIndex)
		{
			if (!ClientProcs[ClientIndex].IsValid())
			{
				continue;
			}

			const FMessageAddress ClientAddr = ClientIndex < ClientAddrs.Num() ? ClientAddrs[ClientIndex] : FMessageAddress();
			if (AppendSlot(UE::MTF::E2E::ClientRoleName(ClientIndex), MoveTemp(ClientProcs[ClientIndex]), ClientAddr))
			{
				++RetainedCount;
			}
		}

		UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: RetainBackendWorkers: %d slot(s) kept warm under guid=%ls (next TryClaim with matching guid warm-re-attaches)", RetainedCount, *SuiteConfigGuid.ToString(EGuidFormats::DigitsWithHyphens));
	}

	void FMTFE2EWarmPool::Release()
	{
		bPrevSuiteAllowedSharedBoundary = false;

		int32 DroppedCount = 0;

		for (int32 SlotIndex = Slots.Num() - 1; SlotIndex >= 0; --SlotIndex)
		{
			if (!Slots[SlotIndex].bClaimedAsAdditional)
			{
				continue;
			}

			DropAdditionalSlot_GameThreadOnly(SlotIndex);
			++DroppedCount;
		}

		int32 ResetCount = 0;
		int32 ForeignDropCount = 0;

		for (int32 SlotIndex = Slots.Num() - 1; SlotIndex >= 0; --SlotIndex)
		{
			FWarmPoolSlot& Slot = Slots[SlotIndex];
			if (!Slot.bClaimed)
			{
				continue;
			}

			// Clear bClaimed now so a same-frame TryClaim from the next suite can re-claim the slot.
			Slot.bClaimed = false;
			Slot.bInUse = false;
			Slot.bClaimedAsAdditional = false;
			Slot.bConfigureSent = false;
			Slot.PendingInitOp = FMTFOpInvocation{};
			Slot.PendingCleanupOp = FMTFOpInvocation{};

			// Foreign worker: we did not spawn it, so never reset it; drop tracking and let its real owner govern its life.
			if (!ShouldResetOnRecycle(Slot.Lifetime))
			{
				if (WireSession.IsValid())
				{
					WireSession->ClearAdvertisedWorker(Slot.RoleTag, Slot.WorkerAddr);
				}

				Slots.RemoveAt(SlotIndex);
				++ForeignDropCount;
				continue;
			}

			// Spawning slot: WorkerAddr unresolved; SendReset to default address would force a Resetting timeout. Let Spawning->Idle complete normally.
			if (Slot.State == EWarmPoolSlotState::Spawning)
			{
				continue;
			}

			RecordWireSend(TEXT("Reset"), Slot.WorkerAddr);
			if (WireSession.IsValid())
			{
				WireSession->SendReset(Slot.WorkerAddr);
				WireSession->ClearWorkerGameNetConnected(Slot.RoleTag);
				WireSession->ClearWorkerConfigured(Slot.RoleTag);
			}

			Slot.State = EWarmPoolSlotState::Resetting;
			Slot.ResetSentTime = FPlatformTime::Seconds();
			// Server only: the reset destroyed the pawns, so the next Configure owes the recycle travel that restores them.
			Slot.bRecycleSessionOnConfigure = (Slot.RoleTag == UE::MTF::E2E::NAME_Server);
			++ResetCount;
		}

		if (ResetCount > 0 || DroppedCount > 0 || ForeignDropCount > 0)
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: Release reset %d slot(s), dropped %d additional, dropped %d foreign", ResetCount, DroppedCount, ForeignDropCount);
		}

		ClearPendingConfigure();
	}

	void FMTFE2EWarmPool::ReleaseAndKill()
	{
		int32 KilledCount = 0;
		for (int32 SlotIndex = Slots.Num() - 1; SlotIndex >= 0; --SlotIndex)
		{
			if (!Slots[SlotIndex].bClaimed)
			{
				continue;
			}

			FWarmPoolSlot& Slot = Slots[SlotIndex];

			// Owned: reap the process we own. Borrowed: ask the worker we did not spawn to exit. Foreign: only drop tracking.
			if (Slot.Lifetime == EWorkerLifetime::Owned)
			{
				if (Slot.Process.IsValid())
				{
					Slot.Process->Cancel();
				}
			}
			else if (ShouldShutdownOnKill(Slot.Lifetime))
			{
				RecordWireSend(TEXT("Shutdown"), Slot.WorkerAddr);
				if (WireSession.IsValid())
				{
					WireSession->SendShutdown(Slot.WorkerAddr);
				}
			}

			if (WireSession.IsValid())
			{
				WireSession->ClearAdvertisedWorker(Slot.RoleTag, Slot.WorkerAddr);
			}

			Slots.RemoveAt(SlotIndex);
			++KilledCount;
		}

		if (KilledCount > 0)
		{
			UE_LOGF(LogMTFE2EProc, Log, "FMTFE2EWarmPool: ReleaseAndKill - killed %d claimed slot(s)", KilledCount);
		}

		ClearPendingConfigure();
	}

	void FMTFE2EWarmPool::ShutdownAll()
	{
		for (FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.Process.IsValid())
			{
				Slot.Process->Cancel();
			}
			else if (ShouldShutdownOnKill(Slot.Lifetime) && WireSession.IsValid())
			{
				// A woken Borrowed worker has no Process; tell it to exit over the wire before the WireSession is destroyed, or it leaks.
				WireSession->SendShutdown(Slot.WorkerAddr);
			}
		}
		Slots.Reset();
		ClearPendingConfigure();

		if (WireSession.IsValid())
		{
			WireSession.Reset();
		}
	}

	const FGuid& FMTFE2EWarmPool::GetSessionGuid() const
	{
		return SessionGuid;
	}

	bool FMTFE2EWarmPool::ExpectsCoSessionWorkers() const
	{
		return bExpectsCoSessionWorkers;
	}

	EWorkerLifetime FMTFE2EWarmPool::GetCoSessionAdoptLifetime() const
	{
		return bAdoptCoSessionWorkersForeign ? EWorkerLifetime::Foreign : EWorkerLifetime::Borrowed;
	}

	FMTFWireSession* FMTFE2EWarmPool::GetWireSession() const
	{
		return WireSession.Get();
	}

	FMessageAddress FMTFE2EWarmPool::GetServerWorkerAddr() const
	{
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.bClaimed && Slot.State == EWarmPoolSlotState::Idle && Slot.RoleTag == UE::MTF::E2E::NAME_Server)
			{
				return Slot.WorkerAddr;
			}
		}
		return FMessageAddress();
	}

	TArray<FMessageAddress> FMTFE2EWarmPool::GetClientWorkerAddrs() const
	{
		TArray<FMessageAddress> Result;
		for (const FWarmPoolSlot& Slot : Slots)
		{
			if (Slot.bClaimed && Slot.State == EWarmPoolSlotState::Idle && Slot.RoleTag != UE::MTF::E2E::NAME_Server)
			{
				Result.Add(Slot.WorkerAddr);
			}
		}
		return Result;
	}

	static constexpr double StuckSlotWarnSeconds = 120.0;

	static double TimeInTransientState(const FWarmPoolSlot& Slot, double Now)
	{
		switch (Slot.State)
		{
		case EWarmPoolSlotState::Spawning:
			return Now - Slot.SpawnTime;

		case EWarmPoolSlotState::Resetting:
			return Now - Slot.ResetSentTime;

		case EWarmPoolSlotState::Disconnecting:
			return Now - Slot.DisconnectSentTime;

		default:
			return 0.0;
		}
	}

	FString FMTFE2EWarmPool::GetLiveStatusText() const
	{
		const double Now = FPlatformTime::Seconds();

		TArray<FString> SlotTexts;
		for (const FWarmPoolSlot& Slot : Slots)
		{
			// Spawning is minutes of legitimate worker boot with its own liveness reaper.
			const bool bWarnableState = Slot.State == EWarmPoolSlotState::Resetting || Slot.State == EWarmPoolSlotState::Disconnecting;
			if (!bWarnableState)
			{
				Slot.bStuckWarnLogged = false;
			}

			// An unclaimed Idle spare is nobody's wait; only slots a backend holds explain a stall.
			if (Slot.State == EWarmPoolSlotState::Idle && !Slot.bClaimed)
			{
				continue;
			}

			const double TimeInState = TimeInTransientState(Slot, Now);
			const FString StateText = TimeInState > 0.0 ? FString::Printf(TEXT("%ls %.0fs"), LexToString(Slot.State), TimeInState) : FString(LexToString(Slot.State));
			const FString WireState = DescribeSlotWireState(Slot, Now);

			SlotTexts.Add(FString::Printf(TEXT("%ls %ls (%ls%ls)"), *Slot.RoleTag.ToString(), *StateText, *DescribeSlotLiveness(Slot, Now), *WireState));

			if (bWarnableState && TimeInState > StuckSlotWarnSeconds && !Slot.bStuckWarnLogged)
			{
				Slot.bStuckWarnLogged = true;
				UE_LOGF(LogMTFE2EProc, Warning, "FMTFE2EWarmPool: slot %ls stuck in %ls for %.0fs (%ls%ls)", *Slot.RoleTag.ToString(), LexToString(Slot.State), TimeInState, *DescribeSlotLiveness(Slot, Now), *WireState);
			}
		}

		return SlotTexts.IsEmpty() ? FString() : FString::Printf(TEXT("pool: %ls"), *FString::Join(SlotTexts, TEXT(", ")));
	}

	int32 FMTFE2EWarmPool::GetSlotProcessId(const FWarmPoolSlot& Slot)
	{
		if (!Slot.Process.IsValid())
		{
			return 0;
		}

#if PLATFORM_WINDOWS
		const FProcHandle Handle = Slot.Process->GetProcessHandle();
		return Handle.IsValid() ? static_cast<int32>(::GetProcessId(Handle.Get())) : 0;
#else
		return 0;
#endif
	}

	TArray<FWarmPoolSlotSnapshot> FMTFE2EWarmPool::GetSlotSnapshots() const
	{
		TArray<FWarmPoolSlotSnapshot> Snapshots;
		Snapshots.Reserve(Slots.Num());

		for (const FWarmPoolSlot& Slot : Slots)
		{
			FWarmPoolSlotSnapshot Snapshot;
			Snapshot.RoleTag = Slot.RoleTag;
			Snapshot.LoadedConfigurationGuid = Slot.LoadedConfigurationGuid;
			Snapshot.State = Slot.State;
			Snapshot.Lifetime = Slot.Lifetime;
			Snapshot.ProcessId = GetSlotProcessId(Slot);
			Snapshot.bClaimed = Slot.bClaimed;
			Snapshot.bInUse = Slot.bInUse;
			Snapshot.SpawnTime = Slot.SpawnTime;
			Snapshot.LastActivityTime = GetLastStdoutTime(Slot.RoleTag);

			Snapshots.Add(Snapshot);
		}

		return Snapshots;
	}

	bool FMTFE2EWarmPool::IsServerRoleTag(FName RoleTag)
	{
		return RoleTag == UE::MTF::E2E::NAME_Server;
	}

	FString FMTFE2EWarmPool::DescribeSlotLiveness(const FWarmPoolSlot& Slot, double Now) const
	{
		// Adopted Borrowed/Foreign slots were never spawned here, so there is no process to poll and no stdout hook.
		if (!Slot.Process.IsValid())
		{
			// Same authority the silent-worker reaper uses: an advertisement is one stamp, liveness pings keep it current.
			const double SecondsSinceSignal = WireSession.IsValid() ? WireSession->SecondsSinceLastLivenessSignal(Slot.RoleTag) : TNumericLimits<double>::Max();
			if (SecondsSinceSignal >= TNumericLimits<double>::Max())
			{
				return TEXT("no proc, never signaled");
			}

			return FString::Printf(TEXT("no proc, signal %.0fs ago"), SecondsSinceSignal);
		}

		// Same OS state that clears FMonitoredProcess::bIsRunning; Update() reports it but is non-const and ticks on single-threaded platforms.
		FProcHandle ProcHandle = Slot.Process->GetProcessHandle();
		if (!ProcHandle.IsValid() || !FPlatformProcess::IsProcRunning(ProcHandle))
		{
			return TEXT("PROC DEAD");
		}

		// Only pool pre-spawn wires OnOutput to NotifySlotStdout; an unstamped slot must report process age under its own label, not a stdout one.
		const double LastStdoutTime = GetLastStdoutTime(Slot.RoleTag);
		if (LastStdoutTime <= 0.0)
		{
			return FString::Printf(TEXT("proc alive, up %.0fs"), Now - Slot.SpawnTime);
		}

		return FString::Printf(TEXT("proc alive, stdout %.0fs ago"), Now - FMath::Max(Slot.SpawnTime, LastStdoutTime));
	}

	FString FMTFE2EWarmPool::DescribeSlotWireState(const FWarmPoolSlot& Slot, double Now) const
	{
		if (!WireSession.IsValid())
		{
			return FString();
		}

		const double AdvertisementAge = WireSession->SecondsSinceLastAdvertisement(Slot.RoleTag);
		if (AdvertisementAge >= TNumericLimits<double>::Max())
		{
			return TEXT("; no advertisement yet");
		}

		// Until a post-send advertisement lands, the role-keyed flags describe the pre-send worker; print the fence gap instead of stale flags.
		const double SendTime = Slot.State == EWarmPoolSlotState::Resetting ? Slot.ResetSentTime : (Slot.State == EWarmPoolSlotState::Disconnecting ? Slot.DisconnectSentTime : 0.0);
		if (SendTime > 0.0 && Now - AdvertisementAge <= SendTime)
		{
			return FString::Printf(TEXT("; last ad %.0fs before %ls send"), SendTime - (Now - AdvertisementAge), LexToString(Slot.State));
		}

		return FString::Printf(TEXT("; settled=%d configured=%d netconn=%d ad=%.0fs"), WireSession->IsRoleSettled(Slot.RoleTag) ? 1 : 0, WireSession->IsRoleConfigured(Slot.RoleTag) ? 1 : 0, WireSession->IsWorkerGameNetConnected(Slot.RoleTag) ? 1 : 0, AdvertisementAge);
	}
}
