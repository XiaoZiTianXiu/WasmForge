// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Quartz/AudioMixerClockHandle.h"
#include "Quartz/QuartzSubsystem.h"
#include "UObject/Package.h"

BEGIN_DEFINE_SPEC(
	FQuartzSubsystemSpec,
	TEXT("Audio.Quartz.Subsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UWorld* World = nullptr;
	UQuartzSubsystem* Subsystem = nullptr;

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	template <typename CallType>
	FString CaptureRaised(CallType&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(Forward<CallType>(Call));
		return Capture.GetCapturedMessage();
	}

	void ExpectRaises(const FString& Raised, const TCHAR* FunctionName, const TCHAR* Reason)
	{
		const FString Prefix = FString::Printf(TEXT("UQuartzSubsystem::%s: "), FunctionName);
		TestTrue(FString::Printf(TEXT("'%s' starts with '%s'"), *Raised, *Prefix), Raised.StartsWith(Prefix));
		TestTrue(FString::Printf(TEXT("'%s' says %s"), *Raised, Reason), Raised.Contains(Reason));
	}

END_DEFINE_SPEC(FQuartzSubsystemSpec)

void FQuartzSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
		World->AddToRoot();
		Subsystem = UQuartzSubsystem::Get(World);
		TestNotNull(TEXT("Quartz subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		World->RemoveFromRoot();
		World->DestroyWorld(/*bInformEngineOfWorld*/ false);
		World = nullptr;
		Subsystem = nullptr;
	});

	It(TEXT("creates, finds and deletes a clock in a world"), [this]()
	{
		if (!Subsystem)
		{
			return;
		}

		// A test world still falls back to the editor's audio device; keep the clock off it, on the subsystem's own manager.
		IConsoleVariable* SimulateNoAudioDevice = IConsoleManager::Get().FindConsoleVariable(TEXT("au.Quartz.SimulateNoAudioDevice"));
		if (!TestNotNull(TEXT("au.Quartz.SimulateNoAudioDevice"), SimulateNoAudioDevice))
		{
			return;
		}
		const int32 OldSimulateNoAudioDevice = SimulateNoAudioDevice->GetInt();
		SimulateNoAudioDevice->Set(1, ECVF_SetByCode);
		ON_SCOPE_EXIT
		{
			SimulateNoAudioDevice->Set(OldSimulateNoAudioDevice, ECVF_SetByCode);
		};

		const FName ClockName(*FString::Printf(TEXT("QuartzSubsystemSpec_%s"), *FGuid::NewGuid().ToString()));
		UQuartzClockHandle* Created = nullptr;
		UQuartzClockHandle* Found = nullptr;
		const FString Raised = CaptureRaised([this, ClockName, &Created, &Found]()
		{
			Created = Subsystem->CreateNewClock(World, ClockName, FQuartzClockSettings());
			Found = Subsystem->GetHandleForClock(World, ClockName);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		TestNotNull(TEXT("Created handle"), Created);
		if (TestNotNull(TEXT("Found handle"), Found))
		{
			TestEqual(TEXT("Found clock name"), Found->GetClockName(), ClockName);
		}
		TestTrue(TEXT("Clock exists"), Subsystem->DoesClockExist(World, ClockName));

		// Removal can be deferred to the clock manager's next update, so only check that deleting doesn't raise.
		TestEqual(TEXT("Raised deleting"), CaptureRaised([this, ClockName]() { Subsystem->DeleteClockByName(World, ClockName); }), FString());
	});

	It(TEXT("raises instead of crashing for a None world context"), [this]()
	{
		if (!Subsystem)
		{
			return;
		}

		const FName ClockName(TEXT("QuartzSubsystemSpecClock"));
		ExpectRaises(CaptureRaised([this, ClockName]() { Subsystem->CreateNewClock(nullptr, ClockName, FQuartzClockSettings()); }), TEXT("CreateNewClock"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this, ClockName]() { Subsystem->DeleteClockByName(nullptr, ClockName); }), TEXT("DeleteClockByName"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this]()
		{
			UQuartzClockHandle* Handle = nullptr;
			Subsystem->DeleteClockByHandle(nullptr, Handle);
		}), TEXT("DeleteClockByHandle"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this, ClockName]() { Subsystem->GetHandleForClock(nullptr, ClockName); }), TEXT("GetHandleForClock"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this]() { Subsystem->GetGameThreadToAudioRenderThreadAverageLatency(nullptr); }), TEXT("GetGameThreadToAudioRenderThreadAverageLatency"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this]() { Subsystem->GetGameThreadToAudioRenderThreadMinLatency(nullptr); }), TEXT("GetGameThreadToAudioRenderThreadMinLatency"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this]() { Subsystem->GetGameThreadToAudioRenderThreadMaxLatency(nullptr); }), TEXT("GetGameThreadToAudioRenderThreadMaxLatency"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this]() { Subsystem->GetRoundTripAverageLatency(nullptr); }), TEXT("GetRoundTripAverageLatency"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this]() { Subsystem->GetRoundTripMinLatency(nullptr); }), TEXT("GetRoundTripMinLatency"), TEXT("WorldContextObject must not be None"));
		ExpectRaises(CaptureRaised([this]() { Subsystem->GetRoundTripMaxLatency(nullptr); }), TEXT("GetRoundTripMaxLatency"), TEXT("WorldContextObject must not be None"));
	});

	It(TEXT("raises for a context that isn't in a world, without creating a clock"), [this]()
	{
		if (!Subsystem)
		{
			return;
		}

		const FName ClockName(*FString::Printf(TEXT("QuartzSubsystemSpec_%s"), *FGuid::NewGuid().ToString()));
		const UObject* WorldlessContext = GetTransientPackage();
		ExpectRaises(CaptureRaised([this, WorldlessContext, ClockName]() { Subsystem->CreateNewClock(WorldlessContext, ClockName, FQuartzClockSettings()); }), TEXT("CreateNewClock"), TEXT("isn't in a world"));
		TestFalse(TEXT("Clock created"), Subsystem->DoesClockExist(World, ClockName));
		ExpectRaises(CaptureRaised([this, WorldlessContext, ClockName]() { Subsystem->GetHandleForClock(WorldlessContext, ClockName); }), TEXT("GetHandleForClock"), TEXT("isn't in a world"));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
