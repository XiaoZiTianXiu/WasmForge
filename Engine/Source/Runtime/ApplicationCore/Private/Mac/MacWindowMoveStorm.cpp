// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Mac/MacWindowMoveStorm.h"

#if !UE_BUILD_SHIPPING

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Mac/CocoaThread.h"
#include "Mac/MacApplication.h"
#include "Mac/MacWindow.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/CString.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Templates/SharedPointer.h"

namespace UE::Mac::WindowMoveDiagnostics
{
	namespace Private
	{
		int32 CurrentDepth = 0;
		int32 MaxDepth = 0;

		// Queued blocks can outlive the drain deadline.
		struct FStormState
		{
			bool bCancelled = false;

			/** Notifications still to be posted. */
			int32 Remaining = 0;

			/** Notifications whose handler has returned. */
			int32 Completed = 0;

			/** The notification body, retained so it can post the next copy of itself. */
			dispatch_block_t NotificationBlock = nil;
		};

		/**
		 * Waits, so the game run loop source is provably signalled before the caller enters the real
		 * handler and pumps. Posting asynchronously lets the main thread schedule the next notification
		 * after the current handler already finished pumping, which drops the nesting entirely.
		 */
		void PostNotification(dispatch_block_t Block)
		{
			MainThreadCall(^{
				GameThreadCall(Block, /*bWait=*/false);
			}, /*bWait=*/true);
		}
	}

	void EnterHandler()
	{
		++Private::CurrentDepth;
		Private::MaxDepth = FMath::Max(Private::MaxDepth, Private::CurrentDepth);
	}

	void LeaveHandler()
	{
		--Private::CurrentDepth;
	}

	int32 GetCurrentDepth()
	{
		return Private::CurrentDepth;
	}

	int32 GetMaxDepth()
	{
		return Private::MaxDepth;
	}

	void ResetMaxDepth()
	{
		Private::MaxDepth = 0;
	}

	int32 RunStorm(int32 NumNotifications)
	{
		using namespace Private;

		if (!MacApplication)
		{
			return INDEX_NONE;
		}

		// The nesting happens on the thread whose run loop gets pumped, so the storm has to start there.
		if ([NSThread gameThread] != [NSThread currentThread] || [NSThread gameThread] == [NSThread mainThread])
		{
			UE_LOGF(LogMac, Warning, "[WindowMoveDispatch] Storm must be started from the game thread.");
			return INDEX_NONE;
		}

		static bool bIsRunningStorm = false;
		if (bIsRunningStorm || CurrentDepth != 0)
		{
			return INDEX_NONE;
		}
		bIsRunningStorm = true;
		ON_SCOPE_EXIT
		{
			bIsRunningStorm = false;
		};

		NumNotifications = FMath::Clamp(NumNotifications, 1, 256);

		TSharedPtr<FMacWindow> TargetWindow;
		{
			FScopeLock Lock(&MacApplication->GetWindowsArrayMutex());
			const TArray<TSharedRef<FMacWindow>>& AllWindows = MacApplication->GetAllWindows();
			if (AllWindows.Num() > 0)
			{
				TargetWindow = AllWindows[0];
			}
		}

		if (!TargetWindow.IsValid())
		{
			UE_LOGF(LogMac, Warning, "[WindowMoveDispatch] Storm needs at least one open window.");
			return INDEX_NONE;
		}

		ResetMaxDepth();

		TSharedRef<FStormState, ESPMode::ThreadSafe> Storm = MakeShared<FStormState, ESPMode::ThreadSafe>();
		Storm->Remaining = NumNotifications - 1;
		TSharedRef<FMacWindow> WindowRef = TargetWindow.ToSharedRef();

		Storm->NotificationBlock = Block_copy(^{
			if (Storm->bCancelled)
			{
				return;
			}
			if (Storm->Remaining > 0)
			{
				--Storm->Remaining;
				PostNotification(Storm->NotificationBlock);
			}

			// The real call site, reached exactly as windowDidChangeScreen: reaches it.
			if (!MacApplication || MacApplication->FindWindowByNSWindow(WindowRef->GetWindowHandle()) != WindowRef)
			{
				Storm->bCancelled = true;
				return;
			}
			MacApplication->OnWindowDidResize(WindowRef, false);
			++Storm->Completed;
		});

		UE_LOGF(LogMac, Log, "[WindowMoveDispatch] Storm: posting %d screen-change notifications.", NumNotifications);

		PostNotification(Storm->NotificationBlock);

		// Stop pumping after the deadline; synchronous calls inside a pump must still complete.
		constexpr double MaxDrainSeconds = 30.0;
		const double DrainStartTime = FPlatformTime::Seconds();
		while (!Storm->bCancelled && Storm->Completed < NumNotifications && (FPlatformTime::Seconds() - DrainStartTime) < MaxDrainSeconds)
		{
			ProcessGameThreadEvents();
		}

		Storm->bCancelled = true;
		Block_release(Storm->NotificationBlock);
		Storm->NotificationBlock = nil;

		const int32 ObservedMaxDepth = GetMaxDepth();
		UE_LOGF(LogMac, Log, "[WindowMoveDispatch] Storm: %d of %d notifications handled, max depth %d.",
			Storm->Completed, NumNotifications, ObservedMaxDepth);

		return Storm->Completed == NumNotifications ? ObservedMaxDepth : INDEX_NONE;
	}
}

static FAutoConsoleCommand GMacSimulateWindowScreenChangeStorm(
	TEXT("Mac.SimulateWindowScreenChangeStorm"),
	TEXT("Posts N (default 32) interleaved window screen-change notifications through the real handler to reproduce window move handler nesting. Non-shipping builds only."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		const int32 RequestedNotifications = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 32;
		UE::Mac::WindowMoveDiagnostics::RunStorm(RequestedNotifications);
	}));

#endif // !UE_BUILD_SHIPPING
