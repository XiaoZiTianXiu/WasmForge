// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "ITerminalSession.h"
#include "STerminal.h"
#include "TerminalSettings.h"

#include "Async/Async.h"
#include "Async/Future.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/Timespan.h"
#include "Widgets/SWindow.h"

#if WITH_DEV_AUTOMATION_TESTS

// Exercises the real per-platform PTY backend (FPosixPTYSession on Linux and macOS, FConPTYSession
// on Windows) through ITerminalSession, and through a real STerminal hosted in a real window,
// covering the session and reader-thread shutdown path that the widget-level STerminal tests stub
// out with a fake session.
//
// Regression guard for UE-387043. The POSIX backend closed the pty master descriptor and then
// joined the reader thread, relying on that close() to wake the reader out of its blocking read();
// on Linux the reader's own reference keeps the open file alive, so the close signals nothing to a
// read() already in progress and the join could block indefinitely while a terminal was torn down.
// The unfixed backend hangs on the first teardown, so one iteration is enough to catch it.

/** Shell pinned for the duration of these tests so the byte stream under test does not depend on
 *  the runner's configuration. Empty on Windows, where the COMSPEC default is what ships. */
static FString GetPinnedShellPath()
{
#if PLATFORM_WINDOWS
	return FString();
#else
	return TEXT("/bin/sh");
#endif
}

/** Pins the shell and clears the startup commands that STerminal reads from UTerminalSettings when
 *  it creates its own session. Restores both on scope exit. */
class FPTYScopedPinnedShell
{
public:
	FPTYScopedPinnedShell()
	{
		Settings = GetMutableDefault<UTerminalSettings>();
		if (Settings)
		{
			PreviousShellExecutablePath = Settings->ShellExecutablePath;
			PreviousStartupCommands = Settings->StartupCommands;

			Settings->ShellExecutablePath = GetPinnedShellPath();
			Settings->StartupCommands.Reset();
		}
	}

	~FPTYScopedPinnedShell()
	{
		if (Settings)
		{
			Settings->ShellExecutablePath = PreviousShellExecutablePath;
			Settings->StartupCommands = PreviousStartupCommands;
		}
	}

	FPTYScopedPinnedShell(const FPTYScopedPinnedShell&) = delete;
	FPTYScopedPinnedShell& operator=(const FPTYScopedPinnedShell&) = delete;

private:
	UTerminalSettings* Settings = nullptr;
	FString PreviousShellExecutablePath;
	TArray<FString> PreviousStartupCommands;
};

/** Bytes of shell output to wait for and assert on, matched to what ExecuteTerminalOutputCommands
 *  produces on each platform. */
#if PLATFORM_WINDOWS
static constexpr int64 ExpectedOutputBytes = 16;
#else
static constexpr int64 ExpectedOutputBytes = 512;
#endif

/** Drive real shell output. POSIX runners get scrollback churn plus real escape sequences; cmd.exe
 *  understands neither, so the Windows leg exercises session startup, a round trip and teardown
 *  rather than the parser. Buffer and parser behaviour is covered by Terminal.STerminal against a
 *  fake session; what is under test here is that real bytes reach the parser at all. */
static void ExecuteTerminalOutputCommands(STerminal& Terminal)
{
#if PLATFORM_WINDOWS
	Terminal.ExecuteCommand(TEXT("echo terminal-pty-test"));
#else
	Terminal.ExecuteCommand(TEXT("i=0; while [ $i -lt 300 ]; do echo \"line $i\"; i=$((i+1)); done"));
	Terminal.ExecuteCommand(TEXT("printf '\\033[31mred\\033[32mgreen\\033[34mblue\\033[0m\\n'"));
	Terminal.ExecuteCommand(TEXT("printf '\\033[2J\\033[H\\033[3J'"));
#endif
}

// -- Session-level spec: no Slate, runs in any application context. --

BEGIN_DEFINE_SPEC(FPTYSessionSpec, "Terminal.PTYSession.Session",
	EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)

	/** Create and start a session against the pinned shell. Returns null and records an error on
	 *  failure: every platform this spec builds for has a backend and a shell. */
	TSharedPtr<ITerminalSession> CreateStartedSession()
	{
		FString Error;
		TSharedPtr<ITerminalSession> Session = ITerminalSession::CreateForCurrentPlatform(Error);
		if (!Session.IsValid())
		{
			AddError(FString::Printf(TEXT("No terminal backend for this platform: %s"), *Error));
			return nullptr;
		}

		if (!Session->Create(GetPinnedShellPath(), FString(), 80, 24))
		{
			AddError(TEXT("Failed to create a PTY session."));
			return nullptr;
		}

		return Session;
	}

	/** Write a command and pump until the session reports bytes back, proving that the shell really
	 *  started and that the reader thread is live and parked on the master descriptor. Create()
	 *  cannot establish this on its own: forkpty() succeeds before the child's exec does, so a
	 *  session whose shell does not exist still reports itself created. */
	int64 WaitForSessionOutput(const TSharedPtr<ITerminalSession>& Session, double TimeoutSeconds)
	{
		const FString Command = TEXT("echo terminal-pty-ready\n");
		const FTCHARToUTF8 CommandUtf8(*Command);
		Session->WriteInput(TArrayView<const uint8>(reinterpret_cast<const uint8*>(CommandUtf8.Get()), CommandUtf8.Length()));

		int64 BytesObserved = 0;
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		while (BytesObserved == 0 && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::Sleep(0.01f);
			BytesObserved += Session->ConsumeOutput().Num();
		}

		return BytesObserved;
	}

END_DEFINE_SPEC(FPTYSessionSpec)

void FPTYSessionSpec::Define()
{
	Describe("Shutdown", [this]()
	{
		It("should complete while the reader is parked on a live shell", [this]()
		{
			TSharedPtr<ITerminalSession> Session = CreateStartedSession();
			if (!Session.IsValid())
			{
				return;
			}

			if (!TestTrue(TEXT("the shell produced output, so the reader is live"), WaitForSessionOutput(Session, 10.0) > 0))
			{
				Session->Shutdown();
				return;
			}

			// Run Shutdown() on a worker so a deadlocked join fails this test rather than wedging
			// the node. Safe here, unlike widget teardown: the lambda holds the session by value, so
			// FReaderRunnable's raw owner pointer stays valid even if the worker never returns.
			TFuture<void> Completed = Async(EAsyncExecution::Thread, [Session]() { Session->Shutdown(); });

			TestTrue(TEXT("Shutdown() returned"), Completed.WaitFor(FTimespan::FromSeconds(30.0)));
		});
	});
}

// -- Widget-level spec: hosts a real window, so it needs a real editor application. --

BEGIN_DEFINE_SPEC(FPTYWidgetLifecycleSpec, "Terminal.PTYSession.WidgetLifecycle",
	EAutomationTestFlags::ProductFilter | EAutomationTestFlags::EditorContext)

	/** Host a real STerminal in a real window and bring it to the state a used terminal tab is in:
	 *  painted, so InitializeTerminal() runs off the geometry path, and focused, so the IME context
	 *  is registered and the destructor's unregister path is exercised. */
	bool BuildHostedTerminal(TSharedPtr<SWindow>& OutWindow, TSharedPtr<STerminal>& OutTerminal)
	{
		if (!FSlateApplication::IsInitialized())
		{
			AddError(TEXT("Slate is not initialized; the widget lifecycle tests need a real application."));
			return false;
		}

		OutTerminal = SNew(STerminal);
		OutWindow = SNew(SWindow)
			.ClientSize(FVector2f(800.0f, 600.0f))
			[
				OutTerminal.ToSharedRef()
			];

		FSlateApplication::Get().AddWindow(OutWindow.ToSharedRef());
		OutWindow->BringToFront();
		FSlateApplication::Get().SetKeyboardFocus(OutTerminal);

		// Painting is what drives InitializeTerminal(), so tick until the session comes up.
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (!OutTerminal->IsSessionRunning() && FPlatformTime::Seconds() < Deadline)
		{
			FSlateApplication::Get().Tick();
			FPlatformProcess::Sleep(0.01f);
		}

		if (!OutTerminal->IsSessionRunning())
		{
			// Separate the two causes: a widget that was never arranged has no cached geometry, so
			// it never reached the paint that starts the session. One that was arranged got that far
			// and the shell itself is the problem. They have different owners.
			const bool bWasArranged = OutTerminal->GetCachedGeometry().GetLocalSize().X > 0.0f;
			AddError(bWasArranged
				? TEXT("The hosted terminal was painted but no session started; the shell could not be launched.")
				: TEXT("The hosted terminal was never painted, so it never initialized; this runner does not arrange hosted windows."));

			DestroyHostedTerminal(OutWindow, OutTerminal);
			return false;
		}

		return true;
	}

	/** Destroy the hosted window, which destroys the terminal through the same window teardown path
	 *  the field crash walked. Deliberately not bounded: bounding it would mean abandoning the
	 *  reader-thread join, and FReaderRunnable holds a raw session pointer, so an abandoned join is
	 *  a use-after-free on a background thread. A hang here is reported by the backend's own
	 *  slow-join warning and then by the harness timeout. */
	void DestroyHostedTerminal(TSharedPtr<SWindow>& Window, TSharedPtr<STerminal>& Terminal)
	{
		// Drop the local reference first so the window owns the last one and ~STerminal runs from
		// window teardown.
		const TWeakPtr<STerminal> DyingTerminal = Terminal;
		Terminal.Reset();

		if (Window.IsValid())
		{
			// Give up focus before the window goes, so the terminal's input context is deactivated
			// through the ordinary focus-lost path rather than left active on a dead window.
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
			FSlateApplication::Get().DestroyWindowImmediately(Window.ToSharedRef());
			Window.Reset();
		}

		// Slate releases some widget references on the following tick, so pump until the terminal is
		// actually gone. Asserted rather than assumed: a terminal that outlives its window keeps its
		// session and its input context registered, which would leak into every later test.
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while (DyingTerminal.IsValid() && FPlatformTime::Seconds() < Deadline)
		{
			FSlateApplication::Get().Tick();
			FPlatformProcess::Sleep(0.01f);
		}

		TestFalse(TEXT("the terminal was destroyed with its window"), DyingTerminal.IsValid());
	}

END_DEFINE_SPEC(FPTYWidgetLifecycleSpec)

void FPTYWidgetLifecycleSpec::Define()
{
	It("should survive init, parsing real shell output, and window teardown", [this]()
	{
		const FPTYScopedPinnedShell PinnedShell;

		TSharedPtr<SWindow> Window;
		TSharedPtr<STerminal> Terminal;
		if (!BuildHostedTerminal(Window, Terminal))
		{
			return;
		}

		int64 BytesObserved = 0;
		Terminal->OnOutputReceived.AddLambda([&BytesObserved](int32 NumBytes)
		{
			BytesObserved += NumBytes;
		});

		ExecuteTerminalOutputCommands(*Terminal);

		// Pump Slate until the output has actually been consumed, using the clock only as a failure
		// deadline rather than as the thing being waited on.
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (BytesObserved < ExpectedOutputBytes && FPlatformTime::Seconds() < Deadline)
		{
			FSlateApplication::Get().Tick();
			FPlatformProcess::Sleep(0.01f);
		}

		TestTrue(FString::Printf(TEXT("the shell output reached the parser (%lld of %lld bytes)"), BytesObserved, ExpectedOutputBytes), BytesObserved >= ExpectedOutputBytes);

		DestroyHostedTerminal(Window, Terminal);
	});

	It("should drain a shell that exits on its own, then survive window teardown", [this]()
	{
		const FPTYScopedPinnedShell PinnedShell;

		TSharedPtr<SWindow> Window;
		TSharedPtr<STerminal> Terminal;
		if (!BuildHostedTerminal(Window, Terminal))
		{
			return;
		}

		int64 BytesObserved = 0;
		Terminal->OnOutputReceived.AddLambda([&BytesObserved](int32 NumBytes)
		{
			BytesObserved += NumBytes;
		});

		// The shell prints and then exits on its own, so the reader observes the hangup and posts an
		// async HandleProcessExited that resets the session from the game thread. The bytes printed
		// immediately before the exit are the ones a reader that stops at the hangup would drop.
		Terminal->ExecuteCommand(TEXT("echo terminal-pty-farewell"));
		Terminal->ExecuteCommand(TEXT("exit"));

		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (Terminal->IsSessionRunning() && FPlatformTime::Seconds() < Deadline)
		{
			FSlateApplication::Get().Tick();
			FPlatformProcess::Sleep(0.01f);
		}

		TestFalse(TEXT("the shell exited on its own"), Terminal->IsSessionRunning());
		TestTrue(FString::Printf(TEXT("the output printed before the exit was drained (%lld bytes)"), BytesObserved), BytesObserved > 0);

		DestroyHostedTerminal(Window, Terminal);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
