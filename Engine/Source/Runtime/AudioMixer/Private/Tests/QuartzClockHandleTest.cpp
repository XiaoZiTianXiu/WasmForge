// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Quartz/AudioMixerClockHandle.h"
#include "Quartz/QuartzSubsystem.h"

BEGIN_DEFINE_SPEC(
	FQuartzClockHandleSpec,
	TEXT("Audio.Quartz.ClockHandle"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UWorld* World = nullptr;
	UQuartzSubsystem* Subsystem = nullptr;
	IConsoleVariable* SimulateNoAudioDevice = nullptr;
	int32 OldSimulateNoAudioDevice = 0;
	FName ClockName;
	UQuartzClockHandle* Handle = nullptr;

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	template <typename CallType>
	FString CaptureRaised(CallType&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(Forward<CallType>(Call));
		return Capture.GetCapturedMessage();
	}

	// The failure text mustn't contain ExpectedSubstring, or the expected-message filter would swallow it.
	void ExpectRaisesContaining(const FString& Raised, const FString& ExpectedSubstring)
	{
		const int32 Index = ExpectedSubstringCount++;
		TestTrue(FString::Printf(TEXT("Expected error %d was raised"), Index), Raised.Contains(ExpectedSubstring));
	}

	int32 ExpectedSubstringCount = 0;

	// Commands a script can send, labelled with the function name their errors should give.
	TArray<TPair<FString, TFunction<void(UQuartzClockHandle*)>>> GetCommands() const
	{
		const UObject* Context = World;
		return {
			{ TEXT("StartClock"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->StartClock(Context, Out); } },
			{ TEXT("StopClock"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->StopClock(Context, false, Out); } },
			{ TEXT("PauseClock"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->PauseClock(Context, Out); } },
			{ TEXT("ResumeClock"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->ResumeClock(Context, Out); } },
			{ TEXT("ResetTransportQuantized"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->ResetTransportQuantized(Context, FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP(), Out); } },
			{ TEXT("NotifyOnQuantizationBoundary"), [Context](UQuartzClockHandle* InHandle) { InHandle->NotifyOnQuantizationBoundary(Context, FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP()); } },
			{ TEXT("StartOtherClock"), [Context](UQuartzClockHandle* InHandle) { InHandle->StartOtherClock(Context, TEXT("QuartzClockHandleSpecOther"), FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP()); } },
			{ TEXT("SubscribeToQuantizationEvent"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->SubscribeToQuantizationEvent(Context, EQuartzCommandQuantization::Beat, FOnQuartzMetronomeEventBP(), Out); } },
			{ TEXT("SubscribeToAllQuantizationEvents"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->SubscribeToAllQuantizationEvents(Context, FOnQuartzMetronomeEventBP(), Out); } },
			{ TEXT("SetMillisecondsPerTick"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->SetMillisecondsPerTick(Context, FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP(), Out, 100.f); } },
			{ TEXT("SetTicksPerSecond"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->SetTicksPerSecond(Context, FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP(), Out, 10.f); } },
			{ TEXT("SetSecondsPerTick"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->SetSecondsPerTick(Context, FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP(), Out, 0.25f); } },
			{ TEXT("SetThirtySecondNotesPerMinute"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->SetThirtySecondNotesPerMinute(Context, FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP(), Out, 960.f); } },
			{ TEXT("SetBeatsPerMinute"), [Context](UQuartzClockHandle* InHandle) { UQuartzClockHandle* Out = nullptr; InHandle->SetBeatsPerMinute(Context, FQuartzQuantizationBoundary(), FOnQuartzCommandEventBP(), Out, 60.f); } },
		};
	}

END_DEFINE_SPEC(FQuartzClockHandleSpec)

void FQuartzClockHandleSpec::Define()
{
	BeforeEach([this]()
	{
		// A test world still falls back to the editor's audio device; keep clocks off it, on the subsystem's own manager.
		SimulateNoAudioDevice = IConsoleManager::Get().FindConsoleVariable(TEXT("au.Quartz.SimulateNoAudioDevice"));
		if (TestNotNull(TEXT("au.Quartz.SimulateNoAudioDevice"), SimulateNoAudioDevice))
		{
			OldSimulateNoAudioDevice = SimulateNoAudioDevice->GetInt();
			SimulateNoAudioDevice->Set(1, ECVF_SetByCode);
		}

		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
		World->AddToRoot();
		Subsystem = UQuartzSubsystem::Get(World);
		ClockName = FName(*FString::Printf(TEXT("QuartzClockHandleSpec_%s"), *FGuid::NewGuid().ToString()));
		Handle = Subsystem ? Subsystem->CreateNewClock(World, ClockName, FQuartzClockSettings()) : nullptr;
		TestNotNull(TEXT("Clock handle"), Handle);
	});

	AfterEach([this]()
	{
		if (Subsystem)
		{
			Subsystem->DeleteClockByName(World, ClockName);
		}
		World->RemoveFromRoot();
		World->DestroyWorld(/*bInformEngineOfWorld*/ false);
		World = nullptr;
		Subsystem = nullptr;
		Handle = nullptr;
		if (SimulateNoAudioDevice)
		{
			SimulateNoAudioDevice->Set(OldSimulateNoAudioDevice, ECVF_SetByCode);
		}
	});

	It(TEXT("names its clock and reports whether it still exists"), [this]()
	{
		if (!Handle)
		{
			return;
		}

		TestEqual(TEXT("Clock name"), Handle->GetClockName(), ClockName);
		TestTrue(TEXT("Exists"), Handle->DoesClockExist(World));
		Subsystem->DeleteClockByName(World, ClockName);
		TestFalse(TEXT("Exists after delete"), Handle->DoesClockExist(World));
	});

	It(TEXT("sends commands to a live clock without raising"), [this]()
	{
		if (!Handle)
		{
			return;
		}

		for (const TPair<FString, TFunction<void(UQuartzClockHandle*)>>& Command : GetCommands())
		{
			TestEqual(FString::Printf(TEXT("Raised by %s"), *Command.Key), CaptureRaised([this, &Command]() { Command.Value(Handle); }), FString());
		}
	});

	It(TEXT("raises from each command once its clock is gone"), [this]()
	{
		if (!Handle)
		{
			return;
		}

		AddExpectedMessage(TEXT("no longer exists"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		Subsystem->DeleteClockByName(World, ClockName);
		for (const TPair<FString, TFunction<void(UQuartzClockHandle*)>>& Command : GetCommands())
		{
			ExpectRaisesContaining(CaptureRaised([this, &Command]() { Command.Value(Handle); }), FString::Printf(TEXT("UQuartzClockHandle::%s: the clock '%s' no longer exists"), *Command.Key, *ClockName.ToString()));
		}
	});

	It(TEXT("raises from a handle that was never connected to a clock"), [this]()
	{
		AddExpectedMessage(TEXT("isn't connected to a clock"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		UQuartzClockHandle* Unconnected = NewObject<UQuartzClockHandle>();
		ExpectRaisesContaining(CaptureRaised([this, Unconnected]() { UQuartzClockHandle* Out = nullptr; Unconnected->StartClock(World, Out); }), TEXT("UQuartzClockHandle::StartClock: this clock handle isn't connected to a clock"));
		TestFalse(TEXT("Exists"), Unconnected->DoesClockExist(World));
	});

	It(TEXT("only logs once au.Quartz.RaiseClockHandleScriptErrors is off"), [this]()
	{
		if (!Handle)
		{
			return;
		}

		IConsoleVariable* RaiseErrors = IConsoleManager::Get().FindConsoleVariable(TEXT("au.Quartz.RaiseClockHandleScriptErrors"));
		if (!TestNotNull(TEXT("au.Quartz.RaiseClockHandleScriptErrors"), RaiseErrors))
		{
			return;
		}
		RaiseErrors->Set(false, ECVF_SetByCode);
		ON_SCOPE_EXIT
		{
			RaiseErrors->Set(true, ECVF_SetByCode);
		};

		AddExpectedMessage(TEXT("no longer exists"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
		Subsystem->DeleteClockByName(World, ClockName);
		UAudioComponent* Component = NewObject<UAudioComponent>();
		TestEqual(TEXT("Raised by StopClock"), CaptureRaised([this]() { UQuartzClockHandle* Out = nullptr; Handle->StopClock(World, false, Out); }), FString());
		TestEqual(TEXT("Raised by PlayQuantized"), CaptureRaised([this, Component]()
		{
			FQuartzQuantizationBoundary Boundary;
			Component->PlayQuantized(World, Handle, Boundary, FOnQuartzCommandEventBP());
		}), FString());
	});

	It(TEXT("unsubscribes from a deleted clock without raising"), [this]()
	{
		if (!Handle)
		{
			return;
		}

		Subsystem->DeleteClockByName(World, ClockName);
		TestEqual(TEXT("Raised"), CaptureRaised([this]()
		{
			UQuartzClockHandle* Out = nullptr;
			Handle->UnsubscribeFromTimeDivision(World, EQuartzCommandQuantization::Beat, Out);
			Handle->UnsubscribeFromAllTimeDivisions(World, Out);
		}), FString());
	});

	Describe(TEXT("PlayQuantized"), [this]()
	{
		It(TEXT("raises for a None clock handle and a deleted clock"), [this]()
		{
			if (!Handle)
			{
				return;
			}

			AddExpectedMessage(TEXT("PlayQuantized:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
			UAudioComponent* Component = NewObject<UAudioComponent>();
			ExpectRaisesContaining(CaptureRaised([this, Component]()
			{
				FQuartzQuantizationBoundary Boundary;
				UQuartzClockHandle* NoHandle = nullptr;
				Component->PlayQuantized(World, NoHandle, Boundary, FOnQuartzCommandEventBP());
			}), TEXT("PlayQuantized: ClockHandle must not be None"));

			Subsystem->DeleteClockByName(World, ClockName);
			ExpectRaisesContaining(CaptureRaised([this, Component]()
			{
				FQuartzQuantizationBoundary Boundary;
				Component->PlayQuantized(World, Handle, Boundary, FOnQuartzCommandEventBP());
			}), FString::Printf(TEXT("PlayQuantized: the clock '%s' no longer exists"), *ClockName.ToString()));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
