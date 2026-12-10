// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Engine/Engine.h"
#include "HAL/PlatformProperties.h"
#include "IMediaModule.h"
#include "IMediaPlayerFactory.h"
#include "MediaSubsystem.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "Templates/UniquePtr.h"

#if WITH_EDITOR
#include "Blueprint/ScriptExceptionCapture.h"
#include "StreamMediaSource.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#endif


namespace UE::MediaAssets::Tests
{
	/** No real player plugin accepts this scheme, so only the fake factories can score on it. */
	const FString FakeUrl(TEXT("mediasubsystemtest://clip"));

	/** A player factory that scores a fixed value on FakeUrl and refuses everything else. */
	class FFakePlayerFactory : public IMediaPlayerFactory
	{
	public:

		FFakePlayerFactory(FName InName, int32 InScore, bool bInSupportsRunningPlatform)
			: Name(InName)
			, Score(InScore)
			, Guid(FGuid::NewGuid())
		{
			Platforms.Add(bInSupportsRunningPlatform ? FString(FPlatformProperties::IniPlatformName()) : FString(TEXT("NoSuchPlatform")));
		}

		virtual bool CanPlayUrl(const FString& Url, const IMediaOptions* Options, TArray<FText>* OutWarnings, TArray<FText>* OutErrors) const override
		{
			return GetPlayabilityConfidenceScore(Url, Options, OutWarnings, OutErrors) > 0;
		}

		virtual int32 GetPlayabilityConfidenceScore(const FString& Url, const IMediaOptions* Options, TArray<FText>* OutWarnings, TArray<FText>* OutErrors) const override
		{
			if (Url != FakeUrl || Score <= 0)
			{
				if (OutErrors)
				{
					OutErrors->Add(FText::FromString(TEXT("Test refusal")));
				}
				return 0;
			}

			if (OutWarnings)
			{
				OutWarnings->Add(FText::FromString(TEXT("Test warning")));
			}
			return Score;
		}

		virtual TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> CreatePlayer(IMediaEventSink& EventSink) override
		{
			return nullptr;
		}

		virtual FText GetDisplayName() const override
		{
			return FText::FromName(Name);
		}

		virtual FName GetPlayerName() const override
		{
			return Name;
		}

		virtual FGuid GetPlayerPluginGUID() const override
		{
			return Guid;
		}

		virtual const TArray<FString>& GetSupportedPlatforms() const override
		{
			return Platforms;
		}

		virtual bool SupportsFeature(EMediaFeature Feature) const override
		{
			return Feature == EMediaFeature::VideoTracks;
		}

		virtual TArray<FString> GetSupportedFileExtensions() const override
		{
			return { TEXT("fake") };
		}

		virtual TArray<FString> GetSupportedUriSchemes() const override
		{
			return { TEXT("mediasubsystemtest") };
		}

	private:

		FName Name;
		int32 Score;
		FGuid Guid;
		TArray<FString> Platforms;
	};

	/** Registers fake factories with the Media module for as long as it lives. */
	class FScopedFakeFactories
	{
	public:

		FScopedFakeFactories()
			: MediaModule(FModuleManager::LoadModulePtr<IMediaModule>("Media"))
		{
		}

		~FScopedFakeFactories()
		{
			if (MediaModule)
			{
				for (const TUniquePtr<FFakePlayerFactory>& Factory : Factories)
				{
					MediaModule->UnregisterPlayerFactory(*Factory);
				}
			}
		}

		FScopedFakeFactories(const FScopedFakeFactories&) = delete;
		FScopedFakeFactories& operator=(const FScopedFakeFactories&) = delete;

		bool IsValid() const
		{
			return MediaModule != nullptr;
		}

		int32 GetNumRegisteredFactories() const
		{
			return MediaModule ? MediaModule->GetPlayerFactories().Num() : 0;
		}

		void Add(FName Name, int32 Score, bool bSupportsRunningPlatform)
		{
			if (MediaModule)
			{
				MediaModule->RegisterPlayerFactory(*Factories.Add_GetRef(MakeUnique<FFakePlayerFactory>(Name, Score, bSupportsRunningPlatform)));
			}
		}

	private:

		IMediaModule* MediaModule;
		TArray<TUniquePtr<FFakePlayerFactory>> Factories;
	};

	const FName LowName(TEXT("MediaSubsystemTestLow"));
	const FName TieAName(TEXT("MediaSubsystemTestTieA"));
	const FName Suffix2Name(TEXT("MediaSubsystemTestSuffix_2"));
	const FName Suffix10Name(TEXT("MediaSubsystemTestSuffix_10"));
	const FName TieBName(TEXT("MediaSubsystemTestTieB"));
	const FName RefusesName(TEXT("MediaSubsystemTestRefuses"));
	const FName OtherPlatformName(TEXT("MediaSubsystemTestOtherPlatform"));

	/** Low 50, a tie at 80 registered in reverse name order, a tie at 60 on numeric suffixes, one that refuses, and one for another platform that would score highest. */
	void AddFakeFactories(FScopedFakeFactories& Fakes)
	{
		Fakes.Add(LowName, 50, true);
		Fakes.Add(TieBName, 80, true);
		Fakes.Add(TieAName, 80, true);
		Fakes.Add(Suffix2Name, 60, true);
		Fakes.Add(Suffix10Name, 60, true);
		Fakes.Add(RefusesName, 0, true);
		Fakes.Add(OtherPlatformName, 1000, false);
	}

	UMediaSubsystem* GetSubsystem()
	{
		return GEngine ? GEngine->GetEngineSubsystem<UMediaSubsystem>() : nullptr;
	}

	template <typename ElementType>
	const ElementType* FindByName(const TArray<ElementType>& Elements, FName ElementType::* NameMember, FName Name)
	{
		return Elements.FindByPredicate([NameMember, Name](const ElementType& Element) { return Element.*NameMember == Name; });
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaSubsystemPlayerPluginsTest, "System.Media.Assets.MediaSubsystem.PlayerPlugins", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)


bool FMediaSubsystemPlayerPluginsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests;

	UMediaSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		AddError(TEXT("The media subsystem is not available."));
		return false;
	}

	FScopedFakeFactories Fakes;
	if (!Fakes.IsValid())
	{
		AddError(TEXT("The Media module is not loaded."));
		return false;
	}
	AddFakeFactories(Fakes);

	// Listing
	const TArray<FMediaPlayerPluginInfo> Plugins = Subsystem->ListPlayerPlugins();
	TestEqual(TEXT("Every registered factory is listed"), Plugins.Num(), Fakes.GetNumRegisteredFactories());

	const FMediaPlayerPluginInfo* Low = FindByName(Plugins, &FMediaPlayerPluginInfo::Name, LowName);
	if (!Low)
	{
		AddError(TEXT("A registered factory is missing from the list."));
		return false;
	}
	TestEqual(TEXT("Display name"), Low->DisplayName.ToString(), LowName.ToString());
	TestTrue(TEXT("Supports the running platform"), Low->bSupportsRunningPlatform);
	TestTrue(TEXT("Platforms"), Low->Platforms == TArray<FString>({ FString(FPlatformProperties::IniPlatformName()) }));
	TestTrue(TEXT("File extensions"), Low->FileExtensions == TArray<FString>({ TEXT("fake") }));
	TestTrue(TEXT("URI schemes"), Low->UriSchemes == TArray<FString>({ TEXT("mediasubsystemtest") }));
	TestTrue(TEXT("Features"), Low->Features == TArray<EMediaFeature>({ EMediaFeature::VideoTracks }));

	const FMediaPlayerPluginInfo* OtherPlatform = FindByName(Plugins, &FMediaPlayerPluginInfo::Name, OtherPlatformName);
	if (!OtherPlatform)
	{
		AddError(TEXT("A factory for another platform is missing from the list."));
		return false;
	}
	TestFalse(TEXT("Other-platform factory does not support the running platform"), OtherPlatform->bSupportsRunningPlatform);

	// Probing a URL the fakes accept
	const FMediaPlayerProbeResult Result = Subsystem->ProbeUrl(FakeUrl);
	TestEqual(TEXT("Probe echoes the URL"), Result.Url, FakeUrl);
	TestEqual(TEXT("Every registered factory is probed"), Result.Plugins.Num(), Fakes.GetNumRegisteredFactories());
	if (Result.Plugins.Num() < 5)
	{
		AddError(TEXT("Too few probe results."));
		return false;
	}
	TestEqual(TEXT("Equal scores are ordered by name"), Result.Plugins[0].PlayerName, TieAName);
	TestEqual(TEXT("Second of the tie"), Result.Plugins[1].PlayerName, TieBName);
	TestEqual(TEXT("Equal scores compare the full name text, so _10 comes before _2"), Result.Plugins[2].PlayerName, Suffix10Name);
	TestEqual(TEXT("Second of the suffixed tie"), Result.Plugins[3].PlayerName, Suffix2Name);
	TestEqual(TEXT("Lower score comes after"), Result.Plugins[4].PlayerName, LowName);
	TestEqual(TEXT("Score is reported"), Result.Plugins[4].ConfidenceScore, 50);
	TestEqual(TEXT("Warnings are collected"), Result.Plugins[4].Warnings.Num(), 1);
	TestEqual(TEXT("Best candidate is selected"), Result.SelectedPlayerName, TieAName);
	TestTrue(TEXT("No desired player for a URL"), Result.DesiredPlayerName.IsNone());

	const FMediaPlayerPluginPlayability* Refuses = FindByName(Result.Plugins, &FMediaPlayerPluginPlayability::PlayerName, RefusesName);
	if (!Refuses)
	{
		AddError(TEXT("A refusing factory is missing from the probe."));
		return false;
	}
	TestEqual(TEXT("A refusing factory scores 0"), Refuses->ConfidenceScore, 0);
	TestEqual(TEXT("Errors are collected"), Refuses->Errors.Num(), 1);

	const FMediaPlayerPluginPlayability* OtherPlatformResult = FindByName(Result.Plugins, &FMediaPlayerPluginPlayability::PlayerName, OtherPlatformName);
	if (!OtherPlatformResult)
	{
		AddError(TEXT("An other-platform factory is missing from the probe."));
		return false;
	}
	TestFalse(TEXT("Other-platform factory is flagged"), OtherPlatformResult->bSupportsRunningPlatform);
	TestEqual(TEXT("Other-platform factory scores 0"), OtherPlatformResult->ConfidenceScore, 0);
	TestTrue(TEXT("Other-platform factory is not asked"), OtherPlatformResult->Warnings.IsEmpty() && OtherPlatformResult->Errors.IsEmpty());

	// Probing a URL nothing accepts is an answer, not an error
	const FMediaPlayerProbeResult Unplayable = Subsystem->ProbeUrl(TEXT("mediasubsystemtest-none://clip"));
	TestTrue(TEXT("Nothing is selected when no plugin can play the URL"), Unplayable.SelectedPlayerName.IsNone());
	TestTrue(TEXT("Every plugin scores 0"), !Unplayable.Plugins.ContainsByPredicate([](const FMediaPlayerPluginPlayability& Playability) { return Playability.ConfidenceScore > 0; }));

	return true;
}


#if WITH_EDITOR

namespace UE::MediaAssets::Tests
{
	/** Runs Call in a script frame, as a Python or MCP call does, and returns the errors it raised. */
	static FString CaptureRaisedErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaSubsystemProbeSourceTest, "System.Media.Assets.MediaSubsystem.ProbeSource", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FMediaSubsystemProbeSourceTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests;

	UMediaSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		AddError(TEXT("The media subsystem is not available."));
		return false;
	}

	FScopedFakeFactories Fakes;
	if (!Fakes.IsValid())
	{
		AddError(TEXT("The Media module is not loaded."));
		return false;
	}
	AddFakeFactories(Fakes);

	const FString RunningPlatformName(FPlatformProperties::IniPlatformName());

	UStreamMediaSource* Source = NewObject<UStreamMediaSource>(GetTransientPackage());
	Source->StreamUrl = FakeUrl;

	// A valid source behaves like its URL
	FMediaPlayerProbeResult Result;
	FString RaisedErrors = CaptureRaisedErrors([Subsystem, Source, &Result]() { Result = Subsystem->ProbeSource(Source); });
	TestTrue(TEXT("A valid source raises nothing"), RaisedErrors.IsEmpty());
	TestEqual(TEXT("The source URL is probed"), Result.Url, FakeUrl);
	TestEqual(TEXT("Best candidate is selected"), Result.SelectedPlayerName, TieAName);

	// A desired player wins even when it is not the best candidate
	Source->PlatformPlayerNames.Add(RunningPlatformName, LowName);
	RaisedErrors = CaptureRaisedErrors([Subsystem, Source, &Result]() { Result = Subsystem->ProbeSource(Source); });
	TestTrue(TEXT("A desired player raises nothing"), RaisedErrors.IsEmpty());
	TestEqual(TEXT("Desired player is reported"), Result.DesiredPlayerName, LowName);
	TestEqual(TEXT("Desired player is selected"), Result.SelectedPlayerName, LowName);

	// A desired player that is not registered makes the open fail
	const FName MissingName(TEXT("MediaSubsystemTestMissing"));
	Source->PlatformPlayerNames.Add(RunningPlatformName, MissingName);
	RaisedErrors = CaptureRaisedErrors([Subsystem, Source, &Result]() { Result = Subsystem->ProbeSource(Source); });
	TestEqual(TEXT("Missing desired player is reported"), Result.DesiredPlayerName, MissingName);
	TestTrue(TEXT("Nothing is selected for a missing desired player"), Result.SelectedPlayerName.IsNone());
	TestTrue(TEXT("A missing desired player raises nothing"), RaisedErrors.IsEmpty());

	// Raise paths. A raise is also logged, so each is declared to keep the run free of unexpected warnings.
	AddExpectedErrorPlain(TEXT("Url is empty."), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("MediaSource is null."), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("is not valid (URL 'not a url')"), EAutomationExpectedErrorFlags::Contains, 1);

	RaisedErrors = CaptureRaisedErrors([Subsystem]() { Subsystem->ProbeUrl(FString()); });
	TestTrue(TEXT("An empty URL raises"), RaisedErrors.Contains(TEXT("Url is empty")));

	RaisedErrors = CaptureRaisedErrors([Subsystem]() { Subsystem->ProbeSource(nullptr); });
	TestTrue(TEXT("A null source raises"), RaisedErrors.Contains(TEXT("MediaSource is null")));

	UStreamMediaSource* InvalidSource = NewObject<UStreamMediaSource>(GetTransientPackage());
	InvalidSource->StreamUrl = TEXT("not a url");
	RaisedErrors = CaptureRaisedErrors([Subsystem, InvalidSource]() { Subsystem->ProbeSource(InvalidSource); });
	TestTrue(TEXT("A source that fails validation raises"), RaisedErrors.Contains(TEXT("is not valid")));

	return true;
}

#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
