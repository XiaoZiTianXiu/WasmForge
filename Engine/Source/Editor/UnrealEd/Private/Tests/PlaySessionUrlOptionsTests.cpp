// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Delegates/Delegate.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Editor/EditorEngineDelegates.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "JsonObjectConverter.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "PlayInEditorDataTypes.h"
#include "PlaySessionUrlOptions.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if PLATFORM_WINDOWS
namespace
{
	class FStandaloneHostTestCleanup
	{
	public:
		FStandaloneHostTestCleanup(uint32 ProcessId, FString InLogPath) : ProcessHandle(FPlatformProcess::OpenProcess(ProcessId)), LogPath(MoveTemp(InLogPath))
		{
		}

		FStandaloneHostTestCleanup(const FStandaloneHostTestCleanup&) = delete;
		FStandaloneHostTestCleanup& operator=(const FStandaloneHostTestCleanup&) = delete;

		~FStandaloneHostTestCleanup()
		{
			if (GEditor)
			{
				GEditor->EndPlayOnLocalPc();
			}

			if (ProcessHandle.IsValid())
			{
				FPlatformProcess::WaitForProcWithTimeout(ProcessHandle, 5.0, 0.01);
				FPlatformProcess::CloseProc(ProcessHandle);
			}

			IFileManager::Get().Delete(*LogPath);
		}

		const FString& GetLogPath() const
		{
			return LogPath;
		}

	private:
		FProcHandle ProcessHandle;
		FString LogPath;
	};
}
#endif

BEGIN_DEFINE_SPEC(FPlaySessionUrlOptionsSpec, "Editor.PIE.UrlOptions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FPlaySessionUrlOptionsSpec)

void FPlaySessionUrlOptionsSpec::Define()
{
	It(TEXT("accepts empty options and clears prior output"), [this]()
	{
		TArray<FString> Options = { TEXT("Old=Value") };
		FText Error = FText::FromString(TEXT("Old error"));
		TestTrue(TEXT("Empty options are valid"), UE::PlaySession::ParseUrlOptions(FString(), Options, Error));
		TestTrue(TEXT("Empty input produces no options"), Options.IsEmpty());
		TestTrue(TEXT("Success clears the error"), Error.IsEmpty());
	});

	It(TEXT("preserves multiple options and valueless flags"), [this]()
	{
		TArray<FString> Options;
		FText Error;
		if (TestTrue(TEXT("Options parse"), UE::PlaySession::ParseUrlOptions(TEXT("?Teams=1?Difficulty=Hard?Flag?Empty="), Options, Error)))
		{
			TestEqual(TEXT("All options are retained"), Options.Num(), 4);
			TestTrue(TEXT("Value is retained"), Options.Contains(TEXT("Teams=1")));
			TestTrue(TEXT("Difficulty is retained"), Options.Contains(TEXT("Difficulty=Hard")));
			TestTrue(TEXT("Flag is retained"), Options.Contains(TEXT("Flag")));
			TestTrue(TEXT("Empty value is retained"), Options.Contains(TEXT("Empty=")));
		}
	});

	It(TEXT("preserves spaces paths negative values and equals in values"), [this]()
	{
		TArray<FString> Options;
		FText Error;
		if (TestTrue(TEXT("Option values parse"), UE::PlaySession::ParseUrlOptions(TEXT("?Alias=Two Words?Path=C:\\Test Path\\?Count=-1?Data=a=b"), Options, Error)))
		{
			TestTrue(TEXT("Spaces are retained"), Options.Contains(TEXT("Alias=Two Words")));
			TestTrue(TEXT("Backslashes and trailing slash are retained"), Options.Contains(TEXT("Path=C:\\Test Path\\")));
			TestTrue(TEXT("Negative value is retained"), Options.Contains(TEXT("Count=-1")));
			TestTrue(TEXT("Additional equals is retained"), Options.Contains(TEXT("Data=a=b")));
		}
	});

	It(TEXT("rejects travel directives malformed keys and process syntax"), [this]()
	{
		for (const FString& Input : { FString(TEXT("Teams=1")), FString(TEXT("/Game/Map?Teams=1")), FString(TEXT("-log")), FString(TEXT("?Name=Player#Portal")), FString(TEXT("?Name=\"Player\"")), FString(TEXT("?Name=Player\n-log")), FString(TEXT("?Name=Player\t-log")), FString(TEXT("?=Value")), FString(TEXT("? Name=Player")), FString(TEXT("?")), FString(TEXT("?Flag?")), FString(TEXT("?Flag??Other")) })
		{
			TArray<FString> Options;
			FText Error;
			TestFalse(*FString::Printf(TEXT("Rejected: %s"), *Input), UE::PlaySession::ParseUrlOptions(Input, Options, Error));
			TestFalse(TEXT("Rejection explains the error"), Error.IsEmpty());
		}

		const TCHAR EmbeddedNullData[] = TEXT("?Name=Player\0Data");
		const FString EmbeddedNull = FString::ConstructFromPtrSize(EmbeddedNullData, static_cast<int32>(UE_ARRAY_COUNT(EmbeddedNullData) - 1));
		TArray<FString> Options;
		FText Error;
		TestFalse(TEXT("Embedded null is rejected"), UE::PlaySession::ParseUrlOptions(EmbeddedNull, Options, Error));
	});

	It(TEXT("rejects a later invalid token without publishing partial options"), [this]()
	{
		TArray<FString> Options = { TEXT("Original=Kept") };
		FText Error;
		TestFalse(TEXT("Malformed key after a valid option is rejected"), UE::PlaySession::ParseUrlOptions(TEXT("?Teams=1?=Value"), Options, Error));
		TestEqual(TEXT("Original output count is unchanged"), Options.Num(), 1);
		TestTrue(TEXT("Original output is unchanged"), Options.Contains(TEXT("Original=Kept")));
	});

	It(TEXT("overrides matching defaults through native URL option addition"), [this]()
	{
		FURL URL;
		URL.AddOption(TEXT("Teams=0"));
		URL.AddOption(TEXT("Baseline=Kept"));
		TArray<FString> Options;
		FText Error;
		if (TestTrue(TEXT("Duplicate keys parse"), UE::PlaySession::ParseUrlOptions(TEXT("?Teams=2?Teams=1?Flag"), Options, Error)))
		{
			for (const FString& Option : Options)
			{
				URL.AddOption(*Option);
			}

			TestEqual(TEXT("Final value wins"), FString(URL.GetOption(TEXT("Teams="), TEXT(""))), FString(TEXT("1")));
			TestEqual(TEXT("Other defaults survive"), FString(URL.GetOption(TEXT("Baseline="), TEXT(""))), FString(TEXT("Kept")));
			TestTrue(TEXT("Flag survives"), URL.HasOption(TEXT("Flag")));
		}
	});

	It(TEXT("preserves removal directives for native URL parsing"), [this]()
	{
		const FString RemovalKey = FString::Printf(TEXT("AutomationPIERemoval_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const FString Input = FString::Printf(TEXT("?%s=Old?-%s?Teams=1"), *RemovalKey, *RemovalKey);
		TArray<FString> Options;
		FText Error;
		if (TestTrue(TEXT("Removal directives parse"), UE::PlaySession::ParseUrlOptions(Input, Options, Error)))
		{
			TestTrue(TEXT("Removal token is retained"), Options.Contains(TEXT("-") + RemovalKey));
			const FURL URL(nullptr, *Input, TRAVEL_Absolute);
			TestFalse(TEXT("Native parser removes the earlier option"), URL.HasOption(*RemovalKey));
			TestEqual(TEXT("Following additions survive"), FString(URL.GetOption(TEXT("Teams="), TEXT(""))), FString(TEXT("1")));
		}
	});

	It(TEXT("rejects malformed options before queuing a local play request"), [this]()
	{
		if (GEditor->IsPlaySessionInProgress() || GEditor->IsPlayingOnLocalPCSession())
		{
			AddError(TEXT("Request validation tests require no active or queued play session."));
			return;
		}

		int32 FailureCount = 0;
		const FDelegateHandle FailureHandle = UE::Editor::PIE::OnStartupFailed.AddLambda([&FailureCount](const FText& Reason)
		{
			++FailureCount;
		});
		ON_SCOPE_EXIT
		{
			UE::Editor::PIE::OnStartupFailed.Remove(FailureHandle);
			if (GEditor->IsPlaySessionRequestQueued())
			{
				GEditor->CancelRequestPlaySession();
			}
		};
		AddExpectedMessagePlain(TEXT("Cannot queue play session:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
		for (const EPlaySessionDestinationType Destination : { EPlaySessionDestinationType::InProcess, EPlaySessionDestinationType::NewProcess })
		{
			FRequestPlaySessionParams Params;
			Params.SessionDestination = Destination;
			Params.AdditionalUrlOptions = TEXT("?=Value");
			GEditor->RequestPlaySession(Params);
			TestFalse(TEXT("Malformed options are not queued"), GEditor->IsPlaySessionRequestQueued());
		}

		TestEqual(TEXT("Refused requests do not publish a global startup failure"), FailureCount, 0);
	});

	It(TEXT("preserves an existing queued request when new options are malformed"), [this]()
	{
		if (GEditor->IsPlaySessionInProgress() || GEditor->IsPlayingOnLocalPCSession())
		{
			AddError(TEXT("Request validation tests require no active or queued play session."));
			return;
		}

		ON_SCOPE_EXIT
		{
			GEditor->CancelRequestPlaySession();
		};
		FRequestPlaySessionParams Params;
		Params.AdditionalUrlOptions = TEXT("?Teams=1");
		GEditor->RequestPlaySession(Params);
		const TOptional<FRequestPlaySessionParams> OriginalRequest = GEditor->GetPlaySessionRequest();
		if (!TestTrue(TEXT("Valid options are queued"), OriginalRequest.IsSet()))
		{
			return;
		}

		Params.AdditionalUrlOptions = TEXT("?=Value");
		AddExpectedMessagePlain(TEXT("Cannot queue play session:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		GEditor->RequestPlaySession(Params);
		const TOptional<FRequestPlaySessionParams> PreservedRequest = GEditor->GetPlaySessionRequest();
		if (TestTrue(TEXT("The existing request remains queued"), PreservedRequest.IsSet()))
		{
			TestEqual(TEXT("The original URL options are retained"), PreservedRequest->AdditionalUrlOptions, OriginalRequest->AdditionalUrlOptions);
			TestTrue(TEXT("The original play settings are retained"), PreservedRequest->EditorPlaySettings == OriginalRequest->EditorPlaySettings);
		}
	});

	It(TEXT("reports invalid options on a direct host launch"), [this]()
	{
		if (GEditor->IsPlaySessionInProgress() || GEditor->IsPlayingOnLocalPCSession() || GEditor->IsPlaySessionRequestQueued())
		{
			AddError(TEXT("Direct launch validation test requires no active or queued play session."));
			return;
		}

		int32 FailureCount = 0;
		int32 LaunchCount = 0;
		const FDelegateHandle FailureHandle = UE::Editor::PIE::OnStartupFailed.AddLambda([&FailureCount](const FText& Reason)
		{
			++FailureCount;
		});
		const FDelegateHandle LaunchHandle = FEditorDelegates::BeginStandaloneLocalPlay.AddLambda([&LaunchCount](uint32 ProcessId)
		{
			++LaunchCount;
		});
		ON_SCOPE_EXIT
		{
			UE::Editor::PIE::OnStartupFailed.Remove(FailureHandle);
			FEditorDelegates::BeginStandaloneLocalPlay.Remove(LaunchHandle);
			GEditor->EndPlayOnLocalPc();
		};
		TStrongObjectPtr<ULevelEditorPlaySettings> PlaySettings(NewObject<ULevelEditorPlaySettings>());
		FRequestPlaySessionParams Params;
		Params.EditorPlaySettings = PlaySettings.Get();
		Params.AdditionalUrlOptions = TEXT("?=Value");
		AddExpectedMessagePlain(TEXT("Cannot launch play session:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		TestFalse(TEXT("Rejected host returns failure"), GEditor->LaunchNewProcess(Params, 0, EPlayNetMode::PIE_ListenServer, true));
		TestEqual(TEXT("Direct launch rejection does not publish a global PIE failure"), FailureCount, 0);
		TestEqual(TEXT("Rejected host does not publish a launch"), LaunchCount, 0);
		TestFalse(TEXT("Rejected host does not retain a process"), GEditor->IsPlayingOnLocalPCSession());
	});

#if PLATFORM_WINDOWS
	It(TEXT("forwards ordinary URL options through the native host launch"), [this]()
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("unattended")))
		{
			AddError(TEXT("The subprocess integration test requires an editor launched with -unattended."));
			return;
		}

		if (GEditor->IsPlaySessionInProgress() || GEditor->IsPlayingOnLocalPCSession())
		{
			AddError(TEXT("Host URL test requires no active play session."));
			return;
		}

		const TWeakObjectPtr<UWorld> OriginalEditorWorld = GEditor->GetEditorWorldContext().World();
		const FString HostLogPath = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("PIEUrlOptions"), TEXT(".log"));
		const FString RemovalKey = FString::Printf(TEXT("AutomationPIERemoval_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		TStrongObjectPtr<ULevelEditorPlaySettings> PlaySettings(NewObject<ULevelEditorPlaySettings>());
		PlaySettings->AdditionalLaunchParameters.Reset();
		PlaySettings->AdditionalServerLaunchParameters.Reset();
		PlaySettings->SetServerPort(0);
		TSharedRef<FJsonObject> SettingsOverrides = MakeShared<FJsonObject>();
		SettingsOverrides->SetStringField(TEXT("serverMapNameOverride"), TEXT("/Engine/Maps/Templates/Template_Default"));
		SettingsOverrides->SetStringField(TEXT("additionalServerGameOptions"), FString::Printf(TEXT("?Teams=0?ServerDefault=Kept?%s=Old"), *RemovalKey));
		if (!TestTrue(TEXT("Host settings are configured"), FJsonObjectConverter::JsonObjectToUStruct(SettingsOverrides, PlaySettings->GetClass(), PlaySettings.Get())))
		{
			return;
		}

		FRequestPlaySessionParams Params;
		Params.EditorPlaySettings = PlaySettings.Get();
		Params.AdditionalUrlOptions = FString::Printf(TEXT("?Teams=1?Difficulty=Hard?Count=-1?Flag?-%s"), *RemovalKey);
		Params.AdditionalStandaloneCommandLineParameters = FString::Printf(TEXT("-unattended -NullRHI -nosound -ExecCmds=\"getall GameModeBase OptionsString,quit\" -abslog=\"%s\""), *HostLogPath);
		uint32 HostProcessId = 0;
		{
			const FDelegateHandle LaunchHandle = FEditorDelegates::BeginStandaloneLocalPlay.AddLambda([&HostProcessId](uint32 ProcessId)
			{
				HostProcessId = ProcessId;
			});
			ON_SCOPE_EXIT
			{
				FEditorDelegates::BeginStandaloneLocalPlay.Remove(LaunchHandle);
			};
			TestTrue(TEXT("Created host returns success"), GEditor->LaunchNewProcess(Params, 0, EPlayNetMode::PIE_ListenServer, true));
		}

		if (!TestTrue(TEXT("Host process was launched"), HostProcessId != 0))
		{
			GEditor->EndPlayOnLocalPc();
			IFileManager::Get().Delete(*HostLogPath);
			return;
		}

		const TSharedRef<FStandaloneHostTestCleanup> HostCleanup = MakeShared<FStandaloneHostTestCleanup>(HostProcessId, HostLogPath);
		const double StartTime = FPlatformTime::Seconds();
		AddCommand(new FFunctionLatentCommand([this, HostCleanup, RemovalKey, OriginalEditorWorld, StartTime, NextPollTime = StartTime]() mutable -> bool
		{
			const double Now = FPlatformTime::Seconds();
			if (Now < NextPollTime)
			{
				return false;
			}

			NextPollTime = Now + 1.0;
			FString Log;
			const bool bLogReadable = FFileHelper::LoadFileToString(Log, *HostCleanup->GetLogPath());
			const bool bHostCompleted = bLogReadable && Log.Contains(TEXT("LogExit: Exiting."));
			if (!bHostCompleted && Now - StartTime < 60.0)
			{
				return false;
			}

			if (!TestTrue(TEXT("Host shuts down after querying its game mode"), bHostCompleted))
			{
				return true;
			}

			TestTrue(TEXT("The parent editor world is retained"), OriginalEditorWorld.Get() == GEditor->GetEditorWorldContext().World());
			TArray<FString> Lines;
			Log.ParseIntoArrayLines(Lines);
			bool bFoundOptions = false;
			for (const FString& Line : Lines)
			{
				FString OptionsString;
				if (Line.Split(TEXT(".OptionsString = "), nullptr, &OptionsString))
				{
					bFoundOptions = true;
					TArray<FString> Options;
					OptionsString.ParseIntoArray(Options, TEXT("?"), true);
					TestTrue(TEXT("Session value reaches the host"), Options.Contains(TEXT("Teams=1")));
					TestFalse(TEXT("Session value overrides the server default"), Options.Contains(TEXT("Teams=0")));
					TestTrue(TEXT("Multiple session options reach the host"), Options.Contains(TEXT("Difficulty=Hard")));
					TestTrue(TEXT("Negative value reaches the host"), Options.Contains(TEXT("Count=-1")));
					TestTrue(TEXT("Flag reaches the host"), Options.Contains(TEXT("Flag")));
					TestTrue(TEXT("Other defaults survive"), Options.Contains(TEXT("ServerDefault=Kept")));
					TestFalse(TEXT("Native removal clears the requested server default"), Options.Contains(RemovalKey + TEXT("=Old")));
				}
			}

			TestTrue(TEXT("Host reports its initialized GameMode.OptionsString"), bFoundOptions);
			return true;
		}));
	});
#endif
}

#endif
