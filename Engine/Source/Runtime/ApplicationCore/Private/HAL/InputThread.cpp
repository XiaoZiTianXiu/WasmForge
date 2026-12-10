// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/InputThread.h"

#include "CoreGlobals.h"
#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/GenericPlatformInputPump.h"
#include "HAL/Event.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformAffinity.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include <atomic>

DEFINE_LOG_CATEGORY(LogInputThread);

static TAutoConsoleVariable<int32> CVarInputThreadHz(
	TEXT("input.Thread.Hz"),
	120,
	TEXT("Target tick rate of the dedicated input thread in Hz. Only used when input.UseInputThread is set."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarUseInputThread(
	TEXT("input.UseInputThread"),
	0,
	TEXT("Whether the dedicated input thread should be running.\n")
	TEXT("Takes effect immediately once FInputThread::Startup has run: setting 1 spawns the thread, 0 stops and joins it.\n")
	TEXT("Override at startup with -InputThread / -NoInputThread on the command line"),
	ECVF_Default);

namespace UE::InputThread::Private
{
	class FInputThreadRunnable final : public FRunnable
	{
	public:
		FInputThreadRunnable()
			: WakeEvent(EEventMode::AutoReset)
		{
			check(IsInGameThread());

			Thread = FRunnableThread::Create(
				this,
				TEXT("InputThread"),
				128 * 1024,
				TPri_AboveNormal,
				FPlatformAffinity::GetInputThreadAffinityMask(),
				EThreadCreateFlags::None);

			check(Thread);
		}

		virtual ~FInputThreadRunnable() override
		{
			check(IsInGameThread());

			bStopRequested.store(true, std::memory_order_release);
			WakeEvent->Trigger();

			if (Thread)
			{
				Thread->WaitForCompletion();
				delete Thread;
				Thread = nullptr;
			}
		}

		// FRunnable
		virtual bool Init() override
		{
			LastTickSeconds = FPlatformTime::Seconds();
			return true;
		}

		virtual uint32 Run() override
		{
			while (!bStopRequested.load(std::memory_order_acquire))
			{
				{
					// Scope the poll only (not the wait below) so the InputThread track in Unreal
					// Insights reflects actual work per tick rather than idle time between ticks.
					TRACE_CPUPROFILER_EVENT_SCOPE(FInputThread::Tick);

					// Poll all devices, which will place any input events into the consumer's queues
					FGenericPlatformInputPump::Get().PollAllDevices();
				}

				// Wait for the required amount of time to hit our target Hz of the input thread
				const double Now      = FPlatformTime::Seconds();
				const double TargetHz = FMath::Max(1.0, double(CVarInputThreadHz.GetValueOnAnyThread()));
				const double TargetDt = 1.0 / TargetHz;
				const double ActualDt = Now - LastTickSeconds;
				LastTickSeconds       = Now;

				if (ActualDt < TargetDt)
				{
					const uint32 WaitMs = uint32(FMath::CeilToInt32((TargetDt - ActualDt) * 1000.0));
					WakeEvent->Wait(WaitMs);
				}
			}

			return 0;
		}

		virtual void Stop() override
		{
			bStopRequested.store(true, std::memory_order_release);
			TriggerWake();
		}

		virtual void Exit() override
		{
			// No work on Exit(): the OS thread is joined and deleted in ~FInputThreadRunnable, not here.
		}

		void TriggerWake()
		{
			WakeEvent->Trigger();
		}

	private:
		FRunnableThread*  Thread = nullptr;
		FEventRef         WakeEvent;
		std::atomic<bool> bStopRequested { false };
		double            LastTickSeconds = 0.0;
	};

	static TUniquePtr<FInputThreadRunnable> GInputThread;
	
	static std::atomic<bool> GInputThreadRunning { false };

	// True between FInputThread::Startup and Shutdown. Gates the input.UseInputThread CVar sink
	// so a runtime toggle before Startup / after Shutdown doesn't spawn a stray thread. Game
	// thread only.
	static bool GInputSystemInitialized = false;

	// Apply -InputThread / -NoInputThread command line overrides to the CVar. Called once
	// at Startup so the override is in effect when Startup samples the CVar.
	static void ApplyCommandLineOverrides()
	{
		const TCHAR* CmdLine = FCommandLine::Get();
		if (FParse::Param(CmdLine, TEXT("NoInputThread")))
		{
			CVarUseInputThread->Set(0, ECVF_SetByCommandline);
		}
		else if (FParse::Param(CmdLine, TEXT("InputThread")))
		{
			CVarUseInputThread->Set(1, ECVF_SetByCommandline);
		}
	}
}

bool FInputThread::ShouldCreateInputThread()
{
	// Only certain platforms can opt into multi-threaded input for now
	if (!FPlatformMisc::AllowInputThread())
	{
		UE_LOG(LogInputThread, Log, TEXT("InputThread disabled: platform has not opted in via FPlatformMisc::AllowInputThread."));
		return false;
	}
	
	// Skip apps that can't render or otherwise can't provide input
	if (!FApp::CanEverRender())
	{
		UE_LOG(LogInputThread, Log, TEXT("InputThread disabled: app cannot render (headless)."));
		return false;
	}
	if (IsRunningCommandlet())
	{
		UE_LOG(LogInputThread, Log, TEXT("InputThread disabled: running as a commandlet."));
		return false;
	}
	if (FApp::IsUnattended() && !FApp::AllowUnattendedInput())
	{
		UE_LOG(LogInputThread, Log, TEXT("InputThread disabled: app is unattended and unattended input is not allowed."));
		return false;
	}
	return true;
}

bool FInputThread::IsUsingInputThread()
{
	return CVarUseInputThread.GetValueOnAnyThread() != 0;
}

bool FInputThread::IsInputPipelineEnabled()
{
	return IsUsingInputThread() && ShouldCreateInputThread();
}

void FInputThread::SetUseInputThread(bool bInUseInputThread)
{
	CVarUseInputThread->Set(bInUseInputThread ? 1 : 0, ECVF_SetByCode);
}

void FInputThread::StartThreadIfWanted()
{
	check(IsInGameThread());

	if (UE::InputThread::Private::GInputThread.IsValid())
	{
		return;
	}

	if (!IsUsingInputThread())
	{
		UE_LOG(LogInputThread, Log, TEXT("InputThread not started: input.UseInputThread is 0."));
		return;
	}

	if (!ShouldCreateInputThread())
	{
		return;
	}
	
	UE::InputThread::Private::GInputThreadRunning.store(true, std::memory_order_release);
	UE::InputThread::Private::GInputThread = MakeUnique<UE::InputThread::Private::FInputThreadRunnable>();
	UE_LOG(LogInputThread, Log, TEXT("InputThread started. Tick rate: %d Hz (CVar input.Thread.Hz)."),
		CVarInputThreadHz.GetValueOnGameThread());
}

void FInputThread::StopThread()
{
	check(IsInGameThread());

	if (!UE::InputThread::Private::GInputThread.IsValid())
	{
		return; // not running
	}
	
	UE::InputThread::Private::GInputThreadRunning.store(false, std::memory_order_release);
	UE_LOG(LogInputThread, Log, TEXT("InputThread stopping."));
	UE::InputThread::Private::GInputThread.Reset();
}

void FInputThread::ReconcileInputPipeline()
{
	check(IsInGameThread());

	const bool bEnabled = IsInputPipelineEnabled();
	const TSharedPtr<GenericApplication> App = FGenericPlatformInputPump::Get().GetApplication();

	// Require the application as well as the CVar: the thread must only run once the proxy is
	// installed, otherwise an off-thread poll would dispatch device input straight to Slate off
	// the game thread. (The game-thread consumer itself is registered unconditionally by
	// GenericApplication::InitializeInputProcessing from FSlateApplication::Create; here we only
	// toggle the proxy + the thread.)
	if (bEnabled && App)
	{
		// Install the proxy BEFORE spawning the thread so every device is wired to the proxy
		// before the thread starts polling them.
		App->SetInputProxyEnabled(true);
		StartThreadIfWanted();
	}
	else
	{
		// Stop the thread BEFORE removing the proxy so no off-thread poll reads a device handler
		// mid-rebind. The consumer stays registered (its queue just goes quiet).
		StopThread();
		if (App)
		{
			App->SetInputProxyEnabled(false);
		}
	}
}

void FInputThread::OnUseInputThreadChanged(IConsoleVariable* /*Variable*/)
{
	if (!UE::InputThread::Private::GInputSystemInitialized)
	{
		return;
	}

	if (!IsInGameThread())
	{
		UE_LOG(LogInputThread, Warning, TEXT("input.UseInputThread changed off the game thread; pipeline not reconciled this change."));
		return;
	}

	ReconcileInputPipeline();
}

void FInputThread::Startup()
{
	check(IsInGameThread());
	checkf(!UE::InputThread::Private::GInputSystemInitialized,
		TEXT("FInputThread::Startup called twice. Pair every Startup with a Shutdown."));

	UE::InputThread::Private::ApplyCommandLineOverrides();
	UE::InputThread::Private::GInputSystemInitialized = true;
	
	CVarUseInputThread.AsVariable()->SetOnChangedCallback(
		FConsoleVariableDelegate::CreateStatic(&FInputThread::OnUseInputThreadChanged));
	
	ReconcileInputPipeline();
}

void FInputThread::Shutdown()
{
	check(IsInGameThread());
	
	StopThread();
	if (const TSharedPtr<GenericApplication> App = FGenericPlatformInputPump::Get().GetApplication())
	{
		App->ShutdownInputProcessing();
	}

	UE::InputThread::Private::GInputSystemInitialized = false;
}

bool FInputThread::IsRunning()
{
	return UE::InputThread::Private::GInputThreadRunning.load(std::memory_order_acquire);
}

FInputThread::FScopedSuspend::FScopedSuspend()
{
	check(IsInGameThread());

	// Remember whether the thread was running so we restore exactly that state on destruction.
	// If it was, stop+join it now so the caller can mutate device message handlers with no
	// off-thread poll in flight.
	bWasRunning = UE::InputThread::Private::GInputThread.IsValid();
	if (bWasRunning)
	{
		FInputThread::StopThread();
	}
}

FInputThread::FScopedSuspend::~FScopedSuspend()
{
	check(IsInGameThread());

	if (bWasRunning)
	{
		FInputThread::ReconcileInputPipeline();
	}
}
