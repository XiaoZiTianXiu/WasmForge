// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolModalDialogPump.h"

#include "Framework/Application/SlateApplication.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"

#include <atomic>

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#elif PLATFORM_MAC
#include "Mac/CocoaThread.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ModelContextProtocol
{
	class FModalDialogPumpAccessor
	{
	public:
		static void TickSlateModal(FModelContextProtocolModalDialogPump& Pump, float DeltaTime) { Pump.HandleSlateModalLoopTick(DeltaTime); }
		static void EnterNativeModal(FModelContextProtocolModalDialogPump& Pump) { Pump.HandlePreModal(); }
		static void LeaveNativeModal(FModelContextProtocolModalDialogPump& Pump) { Pump.HandlePostModal(); }
	};
}

namespace UE::ModelContextProtocol::Tests::ModalDialogPump
{
	struct FScopedNativeModal
	{
		explicit FScopedNativeModal(FModelContextProtocolModalDialogPump& InPump)
			: Pump(InPump)
		{
			FModalDialogPumpAccessor::EnterNativeModal(Pump);
		}

		~FScopedNativeModal()
		{
			FModalDialogPumpAccessor::LeaveNativeModal(Pump);
		}

		FModelContextProtocolModalDialogPump& Pump;
	};

#if PLATFORM_WINDOWS
	/** A native dialog's modal loop runs on the game thread and dispatches the pump's WM_TIMER. */
	struct FWindowsNativeDialogEventLoop
	{
		static constexpr bool bHasNativeDialogTimer = true;
		static constexpr bool bRunsDialogOnMainThread = false;

		/** Only WM_TIMER, so the test does not dispatch unrelated editor input. */
		static void DispatchTimerEvents()
		{
			MSG Message;
			while (::PeekMessageW(&Message, nullptr, WM_TIMER, WM_TIMER, PM_REMOVE))
			{
				::DispatchMessageW(&Message);
			}
		}

		static bool CanWaitForMainThreadDialog()
		{
			return false;
		}

		static void WaitForMainThreadDialog(const std::atomic<bool>&, double)
		{
		}
	};
	using FNativeDialogEventLoop = FWindowsNativeDialogEventLoop;
#elif PLATFORM_MAC
	/** A native dialog runs on the Cocoa main thread while the game thread waits in MainThreadCall, running its run loop in the default mode. */
	struct FMacNativeDialogEventLoop
	{
		static constexpr bool bHasNativeDialogTimer = true;
		static constexpr bool bRunsDialogOnMainThread = true;

		/** One pass of the game thread's run loop in the default mode. Unlike the Windows WM_TIMER filter, this also runs pending GameThreadCall blocks, as every frame's PumpMessages does. */
		static void DispatchTimerEvents()
		{
			ProcessGameThreadEvents();
		}

		/** MainThreadCall runs the block inline, without waiting, when it is called on the main thread. */
		static bool CanWaitForMainThreadDialog()
		{
			return ![NSThread isMainThread];
		}

		/** Waits in MainThreadCall, as FDesktopPlatformMac's dialogs do, while the main thread stands in for the dialog until bCloseDialog is set or TimeoutSeconds pass. */
		static void WaitForMainThreadDialog(const std::atomic<bool>& bCloseDialog, double TimeoutSeconds)
		{
			const std::atomic<bool>* const CloseDialogFlag = &bCloseDialog;
			MainThreadCall(^{
				const double EndTime = FPlatformTime::Seconds() + TimeoutSeconds;
				while (!CloseDialogFlag->load() && FPlatformTime::Seconds() < EndTime)
				{
					FPlatformProcess::Sleep(0.01f);
				}
			}, /* bWait */ true, NSDefaultRunLoopMode);
		}
	};
	using FNativeDialogEventLoop = FMacNativeDialogEventLoop;
#else
	/** Other platforms have no native modal loop, so the pump starts no timer: Linux file dialogs are Slate windows. */
	struct FNullNativeDialogEventLoop
	{
		static constexpr bool bHasNativeDialogTimer = false;
		static constexpr bool bRunsDialogOnMainThread = false;

		static void DispatchTimerEvents()
		{
		}

		static bool CanWaitForMainThreadDialog()
		{
			return false;
		}

		static void WaitForMainThreadDialog(const std::atomic<bool>&, double)
		{
		}
	};
	using FNativeDialogEventLoop = FNullNativeDialogEventLoop;
#endif

	/** Runs the game thread's timer events the way a native dialog's loop would, until Condition holds or TimeoutSeconds pass. */
	template <typename ConditionType>
	void DispatchTimerEventsUntil(ConditionType Condition, double TimeoutSeconds)
	{
		const double EndTime = FPlatformTime::Seconds() + TimeoutSeconds;
		while (!Condition() && FPlatformTime::Seconds() < EndTime)
		{
			FNativeDialogEventLoop::DispatchTimerEvents();
			FPlatformProcess::Sleep(0.01f);
		}
	}
}

BEGIN_DEFINE_SPEC(FModelContextProtocolModalDialogPumpTests, "AIAssistant.ModelContextProtocol.ModalDialogPump", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolModalDialogPumpTests)

void FModelContextProtocolModalDialogPumpTests::Define()
{
	using namespace UE::ModelContextProtocol::Tests::ModalDialogPump;
	using UE::ModelContextProtocol::FModalDialogPumpAccessor;

	It("registers the pump with the engine modal delegates", [this]()
	{
		FModelContextProtocolModalDialogPump Pump([](float) {});
		TestTrue(TEXT("the pump subscribes to PreModal"), FCoreDelegates::PreModal.IsBoundToObject(&Pump));
		TestTrue(TEXT("the pump subscribes to PostModal"), FCoreDelegates::PostModal.IsBoundToObject(&Pump));
		if (FSlateApplication::IsInitialized())
		{
			TestTrue(TEXT("the pump subscribes to Slate modal ticks"), FSlateApplication::Get().GetOnModalLoopTickEvent().IsBoundToObject(&Pump));
		}
	});

	It("services the server from the Slate modal-loop tick", [this]()
	{
		int32 ServiceCount = 0;
		float LastDeltaTime = 0.0f;
		FModelContextProtocolModalDialogPump Pump([&ServiceCount, &LastDeltaTime](float DeltaTime)
		{
			++ServiceCount;
			LastDeltaTime = DeltaTime;
		});
		FModalDialogPumpAccessor::TickSlateModal(Pump, 0.25f);
		TestEqual(TEXT("One service per modal-loop tick"), ServiceCount, 1);
		TestEqual(TEXT("The modal loop's delta time is passed through"), LastDeltaTime, 0.25f);
		TestFalse(TEXT("A Slate modal does not start the native dialog timer"), Pump.IsNativeDialogTimerActive());
	});

	It("keeps test modal events local to the selected pump", [this]()
	{
		int32 ServiceCount = 0;
		int32 OtherServiceCount = 0;
		int32 GlobalModalEventCount = 0;
		FModelContextProtocolModalDialogPump OtherPump([&OtherServiceCount](float) { ++OtherServiceCount; });
		FModelContextProtocolModalDialogPump Pump([&ServiceCount](float) { ++ServiceCount; });
		const FDelegateHandle PreModalHandle = FCoreDelegates::PreModal.AddLambda([&GlobalModalEventCount]() { ++GlobalModalEventCount; });
		const FDelegateHandle PostModalHandle = FCoreDelegates::PostModal.AddLambda([&GlobalModalEventCount]() { ++GlobalModalEventCount; });
		FModalDialogPumpAccessor::TickSlateModal(Pump, 0.25f);
		TestEqual(TEXT("The selected pump services its server from the Slate modal tick"), ServiceCount, 1);
		{
			FScopedNativeModal Modal(Pump);
			TestEqual(TEXT("The selected pump timer follows platform support"), Pump.IsNativeDialogTimerActive(), FNativeDialogEventLoop::bHasNativeDialogTimer);
			TestFalse(TEXT("The other pump does not start a timer"), OtherPump.IsNativeDialogTimerActive());
			Pump.OnNativeDialogTimer();
			TestEqual(TEXT("Only the selected pump services its server from the native timer"), ServiceCount, FNativeDialogEventLoop::bHasNativeDialogTimer ? 2 : 1);
		}
		TestFalse(TEXT("The selected pump timer stops after the native dialog closes"), Pump.IsNativeDialogTimerActive());
		FCoreDelegates::PreModal.Remove(PreModalHandle);
		FCoreDelegates::PostModal.Remove(PostModalHandle);
		TestEqual(TEXT("The other pump does not service its server"), OtherServiceCount, 0);
		TestEqual(TEXT("No process-wide native modal events"), GlobalModalEventCount, 0);
	});

	It("runs the timer only between PreModal and the matching PostModal", [this]()
	{
		FModelContextProtocolModalDialogPump Pump([](float)
		{
		});
		TestFalse(TEXT("Idle before a native dialog"), Pump.IsNativeDialogTimerActive());
		{
			FScopedNativeModal OuterModal(Pump);
			if constexpr (FNativeDialogEventLoop::bHasNativeDialogTimer)
			{
				TestTrue(TEXT("Active during a native dialog"), Pump.IsNativeDialogTimerActive());
				{
					FScopedNativeModal InnerModal(Pump);
					TestTrue(TEXT("Active during a nested native dialog"), Pump.IsNativeDialogTimerActive());
				}
				TestTrue(TEXT("Still active after the nested dialog closes"), Pump.IsNativeDialogTimerActive());
			}
			else
			{
				TestFalse(TEXT("No timer on a platform without a native modal loop"), Pump.IsNativeDialogTimerActive());
			}
		}
		TestFalse(TEXT("Idle after the native dialog closes"), Pump.IsNativeDialogTimerActive());
	});

	It("services the server only while the timer is active and never re-enters", [this]()
	{
		int32 ServiceCount = 0;
		FModelContextProtocolModalDialogPump* PumpPointer = nullptr;
		FModelContextProtocolModalDialogPump Pump([&ServiceCount, &PumpPointer](float DeltaTime)
		{
			++ServiceCount;
			PumpPointer->OnNativeDialogTimer();
		});
		PumpPointer = &Pump;

		Pump.OnNativeDialogTimer();
		TestEqual(TEXT("No service without a native dialog"), ServiceCount, 0);
		{
			FScopedNativeModal Modal(Pump);
			Pump.OnNativeDialogTimer();
		}
		if constexpr (FNativeDialogEventLoop::bHasNativeDialogTimer)
		{
			TestEqual(TEXT("One service, not re-entered from inside the callback"), ServiceCount, 1);
		}
		Pump.OnNativeDialogTimer();
		if constexpr (FNativeDialogEventLoop::bHasNativeDialogTimer)
		{
			TestEqual(TEXT("No service after the native dialog closes"), ServiceCount, 1);
		}
	});

	if constexpr (FNativeDialogEventLoop::bHasNativeDialogTimer)
	{
		It("services the server from the platform timer inside a native dialog's event loop", [this]()
		{
			int32 ServiceCount = 0;
			float LastDeltaTime = 0.0f;
			FModelContextProtocolModalDialogPump Pump([&ServiceCount, &LastDeltaTime](float DeltaTime)
			{
				++ServiceCount;
				LastDeltaTime = DeltaTime;
			});
			{
				FScopedNativeModal Modal(Pump);
				DispatchTimerEventsUntil([&ServiceCount]()
				{
					return ServiceCount >= 2;
				}, 5.0);
			}
			TestTrue(TEXT("The platform timer serviced the server repeatedly"), ServiceCount >= 2);
			TestTrue(TEXT("Delta time is positive"), LastDeltaTime > 0.0f);

			const int32 ServiceCountAtClose = ServiceCount;
			DispatchTimerEventsUntil([]()
			{
				return false;
			}, 0.3);
			TestEqual(TEXT("The platform timer stopped with the native dialog"), ServiceCount, ServiceCountAtClose);
		});
	}

	if constexpr (FNativeDialogEventLoop::bRunsDialogOnMainThread)
	{
		It("services the server from the platform timer while the game thread waits in MainThreadCall", [this]()
		{
			// The editor runs the game thread apart from the Cocoa main thread (MAC_SEPARATE_GAME_THREAD); on the main thread MainThreadCall would run the block inline and not wait.
			if (!TestTrue(TEXT("The game thread is not the Cocoa main thread"), FNativeDialogEventLoop::CanWaitForMainThreadDialog()))
			{
				return;
			}

			// ServiceCount is only touched on the game thread; bServiced is also read by the main thread, which closes the stand-in dialog once it is set.
			int32 ServiceCount = 0;
			std::atomic<bool> bServiced{false};
			FModelContextProtocolModalDialogPump Pump([&ServiceCount, &bServiced](float)
			{
				++ServiceCount;
				bServiced = true;
			});
			{
				FScopedNativeModal Modal(Pump);
				FNativeDialogEventLoop::WaitForMainThreadDialog(bServiced, 5.0);
				TestTrue(TEXT("The platform timer serviced the server while the game thread waited in MainThreadCall"), ServiceCount >= 1);
			}
			TestFalse(TEXT("Idle after the native dialog closes"), Pump.IsNativeDialogTimerActive());

			const int32 ServiceCountAtClose = ServiceCount;
			const std::atomic<bool> bNeverClose{false};
			FNativeDialogEventLoop::WaitForMainThreadDialog(bNeverClose, 0.25);
			TestEqual(TEXT("The platform timer stopped with the native dialog"), ServiceCount, ServiceCountAtClose);
		});
	}
}

#endif
