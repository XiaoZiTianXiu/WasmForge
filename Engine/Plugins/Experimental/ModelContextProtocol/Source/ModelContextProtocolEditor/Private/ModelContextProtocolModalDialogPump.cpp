// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolModalDialogPump.h"

#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CoreMisc.h"
#include "Misc/SlowTask.h"
#include "Templates/UnrealTemplate.h"

#if PLATFORM_WINDOWS
#include "Containers/Map.h"
#include "Windows/WindowsHWrapper.h"
#elif PLATFORM_MAC
#include "Apple/ScopeAutoreleasePool.h"
#include "Mac/CocoaThread.h"
#endif

namespace UE::ModelContextProtocol::Private
{
	/** How often the server is serviced while a native dialog or a slow task blocks the core ticker. */
	static constexpr double BlockedServiceIntervalSeconds = 0.1;

	/** Caps the delta time of one slow-task service, as FSlateApplication::TickTime's MaxQuantumBeforeClamp does for modal-loop ticks, so a gap since the previous service adds at most one quantum to connection idle time. */
	static constexpr double MaxSlowTaskServiceDeltaSeconds = 1.0 / 8.0;

#if PLATFORM_WINDOWS
	/** A Win32 thread timer, which the dialog's modal loop dispatches as WM_TIMER on the game thread. */
	class FWindowsNativeDialogTimer
	{
	public:

		UE_NONCOPYABLE(FWindowsNativeDialogTimer)

		/** The callback is set once, so a callback that stops and restarts the timer never replaces the function that is running. */
		explicit FWindowsNativeDialogTimer(TFunction<void()> InCallback)
			: Callback(MoveTemp(InCallback))
		{
		}

		~FWindowsNativeDialogTimer()
		{
			Stop();
		}

		void Start(double IntervalSeconds)
		{
			Stop();
			TimerIdentifier = ::SetTimer(nullptr, 0, static_cast<UINT>(IntervalSeconds * 1000.0), &TimerProcedure);
			if (TimerIdentifier != 0)
			{
				TimersByIdentifier.Add(TimerIdentifier, this);
			}
		}

		void Stop()
		{
			if (TimerIdentifier == 0)
			{
				return;
			}

			::KillTimer(nullptr, TimerIdentifier);
			TimersByIdentifier.Remove(TimerIdentifier);
			TimerIdentifier = 0;
		}

		bool IsActive() const
		{
			return TimerIdentifier != 0;
		}

	private:

		static void CALLBACK TimerProcedure(HWND, UINT, UINT_PTR InTimerIdentifier, DWORD)
		{
			if (FWindowsNativeDialogTimer* const* Timer = TimersByIdentifier.Find(InTimerIdentifier))
			{
				(*Timer)->Callback();
			}
		}

		/** A thread timer callback receives only its timer identifier. Game thread only. */
		static inline TMap<UINT_PTR, FWindowsNativeDialogTimer*> TimersByIdentifier;

		UINT_PTR TimerIdentifier = 0;
		const TFunction<void()> Callback;
	};
	using FPlatformNativeDialogTimer = FWindowsNativeDialogTimer;
#elif PLATFORM_MAC
	// With one thread for Cocoa and the game, MainThreadCall would run the dialog inline, and the game thread would never run this timer.
	static_assert(MAC_SEPARATE_GAME_THREAD, "The Mac native dialog timer relies on the game thread waiting in MainThreadCall while the main thread runs the dialog.");

	/** An NSTimer in the game thread's default run-loop mode, which MainThreadCall runs by default while the game thread waits for a dialog on the Cocoa main thread. */
	class FMacNativeDialogTimer
	{
	public:

		UE_NONCOPYABLE(FMacNativeDialogTimer)

		/** The callback is set once, so a callback that stops and restarts the timer never replaces the function that is running. */
		explicit FMacNativeDialogTimer(TFunction<void()> InCallback)
			: Callback(MoveTemp(InCallback))
		{
		}

		~FMacNativeDialogTimer()
		{
			Stop();
		}

		void Start(double IntervalSeconds)
		{
			SCOPED_AUTORELEASE_POOL;
			Stop();
			Timer = [[NSTimer scheduledTimerWithTimeInterval:IntervalSeconds repeats:YES block:^(NSTimer*)
			{
				// The game thread's MainThreadCall wait has no pool of its own, and a dialog can stay open for minutes.
				SCOPED_AUTORELEASE_POOL;
				Callback();
			}] retain];
		}

		void Stop()
		{
			if (Timer == nil)
			{
				return;
			}

			[Timer invalidate];
			[Timer release];
			Timer = nil;
		}

		bool IsActive() const
		{
			return Timer != nil;
		}

	private:

		NSTimer* Timer = nil;
		const TFunction<void()> Callback;
	};
	using FPlatformNativeDialogTimer = FMacNativeDialogTimer;
#else
	/** Other platforms have no native modal loop to service: Linux file dialogs are Slate windows, which the Slate modal-loop tick covers. */
	class FNullNativeDialogTimer
	{
	public:

		explicit FNullNativeDialogTimer(TFunction<void()>)
		{
		}

		void Start(double)
		{
		}

		void Stop()
		{
		}

		bool IsActive() const
		{
			return false;
		}
	};
	using FPlatformNativeDialogTimer = FNullNativeDialogTimer;
#endif
}

/** Gives the platform timer a name that the header can forward-declare. */
struct FModelContextProtocolModalDialogPump::FNativeDialogTimer : UE::ModelContextProtocol::Private::FPlatformNativeDialogTimer
{
	explicit FNativeDialogTimer(TFunction<void()> InCallback)
		: UE::ModelContextProtocol::Private::FPlatformNativeDialogTimer(MoveTemp(InCallback))
	{
	}
};

FModelContextProtocolModalDialogPump::FModelContextProtocolModalDialogPump(TFunction<void(float)> InServiceServer)
	: ServiceServer(MoveTemp(InServiceServer))
	, NativeDialogTimer(MakePimpl<FNativeDialogTimer>([this]()
	{
		OnNativeDialogTimer();
	}))
{
	check(IsInGameThread());

	if (FSlateApplication::IsInitialized())
	{
		SlateModalLoopTickHandle = FSlateApplication::Get().GetOnModalLoopTickEvent().AddRaw(this, &FModelContextProtocolModalDialogPump::HandleSlateModalLoopTick);
	}

	PreModalHandle = FCoreDelegates::PreModal.AddRaw(this, &FModelContextProtocolModalDialogPump::HandlePreModal);
	SlowTaskProgressHandle = FSlowTask::OnProgress().AddRaw(this, &FModelContextProtocolModalDialogPump::HandleSlowTaskProgress);
	PostModalHandle = FCoreDelegates::PostModal.AddRaw(this, &FModelContextProtocolModalDialogPump::HandlePostModal);
}

FModelContextProtocolModalDialogPump::~FModelContextProtocolModalDialogPump()
{
	check(IsInGameThread());

	if (SlateModalLoopTickHandle.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().GetOnModalLoopTickEvent().Remove(SlateModalLoopTickHandle);
	}

	FCoreDelegates::PreModal.Remove(PreModalHandle);
	FSlowTask::OnProgress().Remove(SlowTaskProgressHandle);
	FCoreDelegates::PostModal.Remove(PostModalHandle);

	StopNativeDialogTimer();
}

bool FModelContextProtocolModalDialogPump::IsNativeDialogTimerActive() const
{
	return NativeDialogTimer->IsActive();
}

void FModelContextProtocolModalDialogPump::HandleSlateModalLoopTick(float DeltaTime)
{
	Service(DeltaTime);
}

void FModelContextProtocolModalDialogPump::HandleSlowTaskProgress()
{
	if (GIsEditor && !IsRunningCommandlet())
	{
		const double CurrentTime = FPlatformTime::Seconds();
		const double ElapsedSeconds = CurrentTime - LastSlowTaskServiceTime;
		if (ElapsedSeconds < UE::ModelContextProtocol::Private::BlockedServiceIntervalSeconds)
		{
			return;
		}

		LastSlowTaskServiceTime = CurrentTime;
		Service(static_cast<float>(FMath::Min(ElapsedSeconds, UE::ModelContextProtocol::Private::MaxSlowTaskServiceDeltaSeconds)));
	}
}

void FModelContextProtocolModalDialogPump::HandlePreModal()
{
	// FScopedSystemModalMode is constructed by the thread that shows the dialog; only the game thread's dialogs block the server.
	if (!IsInGameThread())
	{
		return;
	}

	if (NativeModalDepth++ == 0)
	{
		StartNativeDialogTimer();
	}
}

void FModelContextProtocolModalDialogPump::HandlePostModal()
{
	// Ignore a PostModal from another thread, or one whose PreModal this pump never counted (the dialog opened before the pump was created).
	if (!IsInGameThread() || NativeModalDepth == 0)
	{
		return;
	}

	if (--NativeModalDepth == 0)
	{
		StopNativeDialogTimer();
	}
}

void FModelContextProtocolModalDialogPump::StartNativeDialogTimer()
{
	LastNativeDialogServiceTime = FPlatformTime::Seconds();

	// No engine timer fires inside a native dialog, so use a platform timer.
	NativeDialogTimer->Start(UE::ModelContextProtocol::Private::BlockedServiceIntervalSeconds);
}

void FModelContextProtocolModalDialogPump::StopNativeDialogTimer()
{
	NativeDialogTimer->Stop();
}

void FModelContextProtocolModalDialogPump::OnNativeDialogTimer()
{
	if (!IsNativeDialogTimerActive())
	{
		return;
	}

	const double CurrentTime = FPlatformTime::Seconds();
	const float DeltaTime = static_cast<float>(CurrentTime - LastNativeDialogServiceTime);
	LastNativeDialogServiceTime = CurrentTime;
	Service(DeltaTime);
}

void FModelContextProtocolModalDialogPump::Service(float DeltaTime)
{
	if (bIsServicing)
	{
		return;
	}

	TGuardValue<bool> ServicingGuard(bIsServicing, true);
	ServiceServer(DeltaTime);
}
