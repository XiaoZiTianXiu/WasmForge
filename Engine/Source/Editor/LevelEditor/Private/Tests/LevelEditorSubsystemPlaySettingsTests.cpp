// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioThread.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "IAssetViewport.h"
#include "LevelEditor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::LevelEditor::PlaySettingsTests
{
	ULevelEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<ULevelEditorSubsystem>() : nullptr;
	}

	/** The user's Editor Preferences, which a request-scoped session must leave alone. */
	struct FSavedPreferences
	{
		FSavedPreferences()
		{
			const ULevelEditorPlaySettings* PlaySettings = GetDefault<ULevelEditorPlaySettings>();
			PlaySettings->GetPlayNetMode(NetMode);
			PlaySettings->GetPlayNumberOfClients(NumClients);
			PlaySettings->GetRunUnderOneProcess(bRunUnderOneProcess);
			PlaySettings->GetServerPort(ServerPort);
			bLaunchSeparateServer = PlaySettings->bLaunchSeparateServer;
		}

		bool operator==(const FSavedPreferences& Other) const
		{
			return NetMode == Other.NetMode
				&& NumClients == Other.NumClients
				&& bRunUnderOneProcess == Other.bRunUnderOneProcess
				&& ServerPort == Other.ServerPort
				&& bLaunchSeparateServer == Other.bLaunchSeparateServer;
		}

		EPlayNetMode NetMode = PIE_Standalone;
		int32 NumClients = 1;
		bool bRunUnderOneProcess = true;
		uint16 ServerPort = 0;
		bool bLaunchSeparateServer = false;
	};

	/** The settings GetPlaySettings returns. Held strongly so they survive garbage collection during latent tests. */
	TStrongObjectPtr<ULevelEditorPlaySettings> CallGetPlaySettings(ULevelEditorSubsystem& Subsystem)
	{
		return TStrongObjectPtr<ULevelEditorPlaySettings>(Subsystem.GetPlaySettings());
	}

	/**
	 * Calls EditorRequestBeginPlayWithSettings within a script context, as an external script would, and returns
	 * the script errors it raised, one per line. The capture claims the errors so other script exception handlers
	 * leave them alone.
	 */
	FString CallBeginPlayWithSettings(ULevelEditorSubsystem& Subsystem, ULevelEditorPlaySettings* Settings)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([&Subsystem, Settings]() { Subsystem.EditorRequestBeginPlayWithSettings(Settings); });
		return Capture.GetCapturedMessage();
	}

	/** Sets PlayNumberOfClients without the clamping of SetPlayNumberOfClients, as set_editor_property with change notifies off would. */
	void SetRawNumberOfClients(FAutomationTestBase& Test, ULevelEditorPlaySettings& Settings, int32 NumClients)
	{
		const FIntProperty* Property = FindFProperty<FIntProperty>(ULevelEditorPlaySettings::StaticClass(), TEXT("PlayNumberOfClients"));
		if (!Property)
		{
			Test.AddError(TEXT("ULevelEditorPlaySettings has no int32 property named PlayNumberOfClients."));
			return;
		}
		Property->SetPropertyValue_InContainer(&Settings, NumClients);
	}

	/** bShowServerDebugDrawingByDefault has no setter. */
	void SetShowServerDebugDrawing(FAutomationTestBase& Test, ULevelEditorPlaySettings& Settings, bool bShow)
	{
		const FBoolProperty* Property = FindFProperty<FBoolProperty>(ULevelEditorPlaySettings::StaticClass(), TEXT("bShowServerDebugDrawingByDefault"));
		if (!Property)
		{
			Test.AddError(TEXT("ULevelEditorPlaySettings has no bool property named bShowServerDebugDrawingByDefault."));
			return;
		}
		Property->SetPropertyValue_InContainer(&Settings, bShow);
	}

	/** Gives the Editor Preferences values opposite to a session's settings, and puts them back when the test ends. */
	class FScopedOpposingPreferences
	{
	public:
		FScopedOpposingPreferences(FAutomationTestBase& Test, const ULevelEditorPlaySettings& SessionSettings)
			: TestForErrors(Test)
		{
			ULevelEditorPlaySettings* Preferences = GetMutableDefault<ULevelEditorPlaySettings>();
			bSavedShowServerDebugDrawing = Preferences->ShowServerDebugDrawingByDefault();
			bSavedEnableGameSound = Preferences->EnableGameSound;

			SetShowServerDebugDrawing(Test, *Preferences, !SessionSettings.ShowServerDebugDrawingByDefault());
			Preferences->EnableGameSound = !SessionSettings.EnableGameSound;
		}

		~FScopedOpposingPreferences()
		{
			ULevelEditorPlaySettings* Preferences = GetMutableDefault<ULevelEditorPlaySettings>();
			SetShowServerDebugDrawing(TestForErrors, *Preferences, bSavedShowServerDebugDrawing);
			Preferences->EnableGameSound = bSavedEnableGameSound;
			Preferences->SaveConfig();
		}

	private:
		FAutomationTestBase& TestForErrors;
		bool bSavedShowServerDebugDrawing = true;
		bool bSavedEnableGameSound = true;
	};

	float ReadTransientPrimaryVolume(FAudioDevice& AudioDevice)
	{
		float Volume = -1.0f;
		FAudioThread::RunCommandOnAudioThread([&AudioDevice, &Volume]() { Volume = AudioDevice.GetTransientPrimaryVolume(); });
		FAudioCommandFence Fence;
		Fence.BeginFence();
		Fence.Wait();
		return Volume;
	}

	bool HasActiveViewport()
	{
		FLevelEditorModule& LevelEditorModule = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
		return LevelEditorModule.GetFirstActiveViewport().IsValid();
	}

	/** Ends a running session and drops a request that has not started yet, so it cannot start during a later test. */
	void EndOrCancelSession()
	{
		if (GEditor->GetPlaySessionRequest().IsSet())
		{
			GEditor->CancelRequestPlaySession();
		}
		if (GEditor->IsPlayingSessionInEditor())
		{
			GEditor->RequestEndPlayMap();
		}
	}

	/** The PIE worlds that have begun play, not counting a hidden dedicated server, by net mode. */
	struct FPIEWorldCounts
	{
		int32 Total = 0;
		int32 Standalone = 0;
		int32 ListenServer = 0;
		int32 Client = 0;

		bool operator==(const FPIEWorldCounts& Other) const
		{
			return Total == Other.Total && Standalone == Other.Standalone && ListenServer == Other.ListenServer && Client == Other.Client;
		}

		FString ToString() const
		{
			return FString::Printf(TEXT("%d worlds (%d standalone, %d listen server, %d client)"), Total, Standalone, ListenServer, Client);
		}
	};

	FPIEWorldCounts CountPIEWorlds()
	{
		FPIEWorldCounts Counts;
		for (const FWorldContext& Context : GEditor->GetWorldContexts())
		{
			const UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || Context.RunAsDedicated || !World || !World->HasBegunPlay())
			{
				continue;
			}

			++Counts.Total;
			switch (World->GetNetMode())
			{
			case NM_ListenServer:
				++Counts.ListenServer;
				break;
			case NM_Client:
				++Counts.Client;
				break;
			default:
				++Counts.Standalone;
				break;
			}
		}
		return Counts;
	}

	/** What CountPIEWorlds should report once a session started with Settings is running. */
	FPIEWorldCounts ExpectedPIEWorlds(const ULevelEditorPlaySettings& Settings)
	{
		EPlayNetMode NetMode = PIE_Standalone;
		Settings.GetPlayNetMode(NetMode);
		int32 NumClients = 1;
		Settings.GetPlayNumberOfClients(NumClients);

		FPIEWorldCounts Counts;
		Counts.Total = NumClients;
		switch (NetMode)
		{
		case PIE_ListenServer:
			// The first instance is the listen server and the others connect to it as clients.
			Counts.ListenServer = 1;
			Counts.Client = NumClients - 1;
			break;
		case PIE_Client:
			Counts.Client = NumClients;
			break;
		default:
			Counts.Standalone = NumClients;
			break;
		}
		return Counts;
	}

	/**
	 * Starts a session through EditorRequestBeginPlayWithSettings and checks it once it is running, then
	 * ends it. The request is only picked up on a later tick, so this has to be latent.
	 */
	class FBeginPlayWithSettingsCommand : public IAutomationLatentCommand
	{
	public:
		/** OnRunning, if set, runs once the session is up, before it is ended. */
		FBeginPlayWithSettingsCommand(FAutomationTestBase& InTest, TStrongObjectPtr<ULevelEditorPlaySettings> InSettings, TFunction<void()> InOnRunning = nullptr)
			: Test(InTest)
			, Settings(MoveTemp(InSettings))
			, OnRunning(MoveTemp(InOnRunning))
		{
		}

		virtual ~FBeginPlayWithSettingsCommand() override
		{
			if (GEditor)
			{
				EndOrCancelSession();
			}
		}

		virtual bool Update() override
		{
			switch (Phase)
			{
			case EPhase::Request:
			{
				ULevelEditorSubsystem* Subsystem = GetSubsystem();
				if (!Subsystem)
				{
					Test.AddError(TEXT("Level editor subsystem is not available."));
					return true;
				}

				const FString Errors = CallBeginPlayWithSettings(*Subsystem, Settings.Get());
				if (!Errors.IsEmpty())
				{
					Test.AddError(FString::Printf(TEXT("EditorRequestBeginPlayWithSettings raised: %s"), *Errors));
					return true;
				}
				Phase = EPhase::WaitForStart;
				return false;
			}
			case EPhase::WaitForStart:
			{
				const FPIEWorldCounts Expected = ExpectedPIEWorlds(*Settings);
				if (CountPIEWorlds() == Expected)
				{
					Test.TestTrue(TEXT("Editor Preferences are unchanged by the session"), FSavedPreferences() == PreferencesBefore);
					if (OnRunning)
					{
						OnRunning();
					}
					BeginEnding();
					return false;
				}
				if (GetCurrentRunTime() > TimeoutSeconds)
				{
					Test.AddError(FString::Printf(TEXT("Expected %s but found %s after %.0f seconds."), *Expected.ToString(), *CountPIEWorlds().ToString(), TimeoutSeconds));
					BeginEnding();
				}
				return false;
			}
			case EPhase::WaitForEnd:
			default:
				if (!GEditor->IsPlayingSessionInEditor())
				{
					return true;
				}
				if (GetCurrentRunTime() - EndRequestedSeconds > TimeoutSeconds)
				{
					Test.AddError(FString::Printf(TEXT("The session did not end within %.0f seconds."), TimeoutSeconds));
					return true;
				}
				return false;
			}
		}

	private:
		enum class EPhase
		{
			Request,
			WaitForStart,
			WaitForEnd,
		};

		void BeginEnding()
		{
			EndOrCancelSession();
			EndRequestedSeconds = GetCurrentRunTime();
			Phase = EPhase::WaitForEnd;
		}

		static constexpr double TimeoutSeconds = 60.0;

		FAutomationTestBase& Test;
		double EndRequestedSeconds = 0.0;
		TStrongObjectPtr<ULevelEditorPlaySettings> Settings;
		TFunction<void()> OnRunning;
		FSavedPreferences PreferencesBefore;
		EPhase Phase = EPhase::Request;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelEditorSubsystemPlaySettingsReadBackTest,
	"Editor.LevelEditor.Subsystem.PlaySettingsReadBack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelEditorSubsystemPlaySettingsReadBackTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelEditor::PlaySettingsTests;

	ULevelEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	const FSavedPreferences Preferences;
	const TStrongObjectPtr<ULevelEditorPlaySettings> Settings = CallGetPlaySettings(*Subsystem);
	if (!TestNotNull(TEXT("Settings"), Settings.Get()))
	{
		return false;
	}

	// A copy, so that scripts changing it leave the user's preferences alone.
	TestNotEqual(TEXT("Settings is not the Editor Preferences object"), static_cast<const UObject*>(Settings.Get()), static_cast<const UObject*>(GetDefault<ULevelEditorPlaySettings>()));
	TestEqual(TEXT("Settings is in the transient package"), Settings->GetOutermost(), GetTransientPackage());

	EPlayNetMode NetMode = PIE_Standalone;
	Settings->GetPlayNetMode(NetMode);
	int32 NumClients = 0;
	Settings->GetPlayNumberOfClients(NumClients);
	bool bRunUnderOneProcess = false;
	Settings->GetRunUnderOneProcess(bRunUnderOneProcess);
	uint16 ServerPort = 0;
	Settings->GetServerPort(ServerPort);

	TestEqual(TEXT("NetMode"), NetMode, Preferences.NetMode);
	TestEqual(TEXT("NumClients"), NumClients, Preferences.NumClients);
	TestEqual(TEXT("bRunUnderOneProcess"), bRunUnderOneProcess, Preferences.bRunUnderOneProcess);
	TestEqual(TEXT("bLaunchSeparateServer"), Settings->bLaunchSeparateServer, Preferences.bLaunchSeparateServer);
	TestEqual(TEXT("ServerPort"), ServerPort, Preferences.ServerPort);

	Settings->SetPlayNumberOfClients(Preferences.NumClients == 3 ? 2 : 3);
	TestTrue(TEXT("Editor Preferences are unchanged by changing the copy"), FSavedPreferences() == Preferences);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelEditorSubsystemPlaySettingsInvalidSettingsTest,
	"Editor.LevelEditor.Subsystem.PlaySettingsInvalidSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelEditorSubsystemPlaySettingsInvalidSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelEditor::PlaySettingsTests;

	ULevelEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// If a regression lets a request through, drop it so it cannot start a session during a later test.
	ON_SCOPE_EXIT
	{
		EndOrCancelSession();
	};

	// Raising a script error also logs it as a LogScript warning, which the automation settings may
	// elevate to an error or suppress. A negative count ignores the message whether or not it is seen.
	AddExpectedMessagePlain(TEXT("EditorRequestBeginPlayWithSettings:"), EAutomationExpectedMessageFlags::Contains, -1);

	const FSavedPreferences PreferencesBefore;
	const TStrongObjectPtr<ULevelEditorPlaySettings> Valid = CallGetPlaySettings(*Subsystem);
	if (!TestNotNull(TEXT("Settings"), Valid.Get()))
	{
		return false;
	}

	const auto ErrorsOf = [Subsystem](ULevelEditorPlaySettings* Settings)
	{
		return CallBeginPlayWithSettings(*Subsystem, Settings);
	};

	const FString NumClientsError = FString::Printf(TEXT("PlayNumberOfClients must be between 1 and %d"), MAX_PIE_INSTANCES - 1);
	const FString ServerPortError(TEXT("ServerPort must be between 1 and 65535"));

	TestTrue(TEXT("Null settings raise"), ErrorsOf(nullptr).Contains(TEXT("Settings must not be None")));

	// SetPlayNumberOfClients clamps, so the invalid counts are written to the property directly.
	const TStrongObjectPtr<ULevelEditorPlaySettings> Settings(DuplicateObject(Valid.Get(), GetTransientPackage()));
	SetRawNumberOfClients(*this, *Settings, 0);
	TestTrue(TEXT("NumClients 0 raises"), ErrorsOf(Settings.Get()).Contains(NumClientsError));
	SetRawNumberOfClients(*this, *Settings, -1);
	TestTrue(TEXT("NumClients -1 raises"), ErrorsOf(Settings.Get()).Contains(NumClientsError));
	SetRawNumberOfClients(*this, *Settings, MAX_PIE_INSTANCES);
	TestTrue(TEXT("NumClients one above the maximum raises"), ErrorsOf(Settings.Get()).Contains(NumClientsError));

	Settings->SetPlayNumberOfClients(MAX_PIE_INSTANCES + 5);
	int32 ClampedNumClients = 0;
	Settings->GetPlayNumberOfClients(ClampedNumClients);
	TestEqual(TEXT("SetPlayNumberOfClients clamps to the maximum"), ClampedNumClients, MAX_PIE_INSTANCES - 1);

	Settings->SetPlayNumberOfClients(1);
	Settings->SetServerPort(0);
	TestTrue(TEXT("ServerPort 0 raises"), ErrorsOf(Settings.Get()).Contains(ServerPortError));

	// A valid request would start a session, so it can only be exercised here when it is going to be refused.
	if (!HasActiveViewport())
	{
		TestTrue(TEXT("Valid settings without an active level viewport raise"),
			ErrorsOf(Valid.Get()).Contains(TEXT("no active level viewport")));
	}

	TestFalse(TEXT("No session is requested"), GEditor->GetPlaySessionRequest().IsSet());
	TestFalse(TEXT("No session is running"), GEditor->IsPlayingSessionInEditor());
	TestTrue(TEXT("Editor Preferences are unchanged"), FSavedPreferences() == PreferencesBefore);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelEditorSubsystemRequestBeginPlayWithSettingsTest,
	"Editor.LevelEditor.Subsystem.RequestBeginPlayWithSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FLevelEditorSubsystemRequestBeginPlayWithSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelEditor::PlaySettingsTests;

	ULevelEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	if (!TestFalse(TEXT("No session is running before the test"), GEditor->IsPlayingSessionInEditor()))
	{
		return false;
	}
	if (!HasActiveViewport())
	{
		AddWarning(TEXT("Skipped: there is no active level viewport to play in."));
		return true;
	}

	// Where RemoteSession and NetworkServiceDiscovery are enabled, starting PIE registers an mDNS service
	// and ending PIE soon after cancels the pending registration, which is logged as an error. A negative
	// count ignores any number of occurrences, including none, as one is logged per network adapter and
	// none where those plugins are off.
	AddExpectedError(TEXT("LogNetworkServiceDiscovery: Windows: Registration failed"), EAutomationExpectedErrorFlags::Contains, -1);

	// NumClients differs from the saved value so it cannot pass by accident, and the session's net modes
	// show whether NetMode was applied: one listen server and the rest clients, not standalone.
	TStrongObjectPtr<ULevelEditorPlaySettings> Settings = CallGetPlaySettings(*Subsystem);
	if (!TestNotNull(TEXT("Settings"), Settings.Get()))
	{
		return false;
	}

	int32 SavedNumClients = 1;
	Settings->GetPlayNumberOfClients(SavedNumClients);
	Settings->SetPlayNetMode(PIE_ListenServer);
	Settings->SetRunUnderOneProcess(true);
	Settings->bLaunchSeparateServer = false;
	Settings->SetPlayNumberOfClients(SavedNumClients == 3 ? 2 : 3);

	ADD_LATENT_AUTOMATION_COMMAND(FBeginPlayWithSettingsCommand(*this, MoveTemp(Settings)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelEditorSubsystemSessionSettingsOverPreferencesTest,
	"Editor.LevelEditor.Subsystem.SessionSettingsOverPreferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FLevelEditorSubsystemSessionSettingsOverPreferencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelEditor::PlaySettingsTests;

	ULevelEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	if (!TestFalse(TEXT("No session is running before the test"), GEditor->IsPlayingSessionInEditor()))
	{
		return false;
	}
	if (!HasActiveViewport())
	{
		AddWarning(TEXT("Skipped: there is no active level viewport to play in."));
		return true;
	}

	AddExpectedError(TEXT("LogNetworkServiceDiscovery: Windows: Registration failed"), EAutomationExpectedErrorFlags::Contains, -1);

	TStrongObjectPtr<ULevelEditorPlaySettings> Settings = CallGetPlaySettings(*Subsystem);
	if (!TestNotNull(TEXT("Settings"), Settings.Get()))
	{
		return false;
	}

	// Server debug drawing only reaches clients of a dedicated server, so play as a client of an in-process one.
	Settings->SetPlayNetMode(PIE_Client);
	Settings->SetRunUnderOneProcess(true);
	Settings->bLaunchSeparateServer = false;
	Settings->SetPlayNumberOfClients(1);
	SetShowServerDebugDrawing(*this, *Settings, false);
	Settings->EnableGameSound = true;

	TSharedRef<FScopedOpposingPreferences> OpposingPreferences = MakeShared<FScopedOpposingPreferences>(*this, *Settings);

	const auto CheckClient = [this, OpposingPreferences]()
	{
		for (const FWorldContext& Context : GEditor->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || Context.RunAsDedicated || !Context.GameViewport || !World)
			{
				continue;
			}

			TestFalse(TEXT("Client server debug drawing follows the session settings"), Context.GameViewport->EngineShowFlags.ServerDrawDebug != 0);

			// Each map load during PIE re-applies the game sound setting.
			if (FAudioDevice* AudioDevice = World->GetAudioDeviceRaw())
			{
				AudioDevice->SetTransientPrimaryVolume(1.0f);
				GEditor->ResetPIEAudioSetting(World);
				TestEqual(TEXT("A map load keeps game sound as the session settings have it"), ReadTransientPrimaryVolume(*AudioDevice), 1.0f);
			}
			else
			{
				AddInfo(TEXT("The client has no audio device, so the game sound check was skipped."));
			}
			return;
		}
		AddError(TEXT("No PIE client with a game viewport was found."));
	};

	ADD_LATENT_AUTOMATION_COMMAND(FBeginPlayWithSettingsCommand(*this, MoveTemp(Settings), CheckClient));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
