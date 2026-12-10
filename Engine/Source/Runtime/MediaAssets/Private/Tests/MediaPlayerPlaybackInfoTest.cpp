// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "HAL/PlatformTime.h"
#include "IMediaCache.h"
#include "IMediaControls.h"
#include "IMediaModule.h"
#include "IMediaPlayer.h"
#include "IMediaPlayerFactory.h"
#include "IMediaPlayerLifecycleManager.h"
#include "IMediaTicker.h"
#include "IMediaTracks.h"
#include "IMediaView.h"
#include "Math/RangeSet.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaPlayerPlaybackInfo.h"
#include "MediaSamples.h"
#include "Misc/Guid.h"
#include "Misc/Variant.h"
#include "Modules/ModuleManager.h"
#include "StreamMediaSource.h"
#include "Templates/Function.h"
#include "UObject/Package.h"


namespace UE::MediaAssets::Tests::PlaybackInfo
{
	/** No real player plugin accepts this scheme, so only the fake factory can open it. */
	const FString FakeUrl(TEXT("playbackinfotest://clip"));
	const FName FakePlayerName(TEXT("PlaybackInfoTestPlayer"));
	const FString FakeSectionTitle(TEXT("PlaybackInfoTestPlayer"));

	/** A stopped player with one 640x360 24 fps video track, a decoder name, and a section of its own in the playback info. */
	class FFakePlaybackInfoPlayer
		: public IMediaPlayer
		, public IMediaCache
		, public IMediaControls
		, public IMediaTracks
		, public IMediaView
	{
	public:

		explicit FFakePlaybackInfoPlayer(const FGuid& InPluginGuid)
			: PluginGuid(InPluginGuid)
		{
		}

		// IMediaPlayer

		using IMediaPlayer::Open;

		virtual void Close() override
		{
			Url.Empty();
		}

		virtual IMediaCache& GetCache() override
		{
			return *this;
		}

		virtual IMediaControls& GetControls() override
		{
			return *this;
		}

		virtual FString GetInfo() const override
		{
			return FString();
		}

		virtual FVariant GetMediaInfo(FName InfoName) const override
		{
			return (InfoName == UMediaPlayer::MediaInfoNameVideoDecoderProvider.Resolve()) ? FVariant(FString(TEXT("FakeDecoder"))) : FVariant();
		}

		virtual void GetPlaybackInfo(TArray<FMediaPlaybackInfoSection>& OutSections) const override
		{
			OutSections.Emplace_GetRef(FakeSectionTitle).AddRow(TEXT("Fake"), TEXT("1"), EMediaPlaybackInfoStatus::Warning);
		}

		virtual FGuid GetPlayerPluginGUID() const override
		{
			return PluginGuid;
		}

		virtual IMediaSamples& GetSamples() override
		{
			return Samples;
		}

		virtual FString GetStats() const override
		{
			return FString();
		}

		virtual IMediaTracks& GetTracks() override
		{
			return *this;
		}

		virtual FString GetUrl() const override
		{
			return Url;
		}

		virtual IMediaView& GetView() override
		{
			return *this;
		}

		virtual bool Open(const FString& InUrl, const IMediaOptions* Options) override
		{
			Url = InUrl;
			return true;
		}

		virtual bool Open(const TSharedRef<FArchive, ESPMode::ThreadSafe>& Archive, const FString& OriginalUrl, const IMediaOptions* Options) override
		{
			return false;
		}

		// IMediaControls

		virtual bool CanControl(EMediaControl Control) const override
		{
			return false;
		}

		virtual FTimespan GetDuration() const override
		{
			return FTimespan::FromSeconds(10.0);
		}

		virtual float GetRate() const override
		{
			return 0.0f;
		}

		virtual EMediaState GetState() const override
		{
			return Url.IsEmpty() ? EMediaState::Closed : EMediaState::Stopped;
		}

		virtual EMediaStatus GetStatus() const override
		{
			return EMediaStatus::None;
		}

		virtual TRangeSet<float> GetSupportedRates(EMediaRateThinning Thinning) const override
		{
			return TRangeSet<float>();
		}

		virtual FTimespan GetTime() const override
		{
			return FTimespan::Zero();
		}

		virtual bool IsLooping() const override
		{
			return false;
		}

		virtual bool Seek(const FTimespan& Time) override
		{
			return false;
		}

		virtual bool SetLooping(bool Looping) override
		{
			return false;
		}

		virtual bool SetRate(float Rate) override
		{
			return false;
		}

		// IMediaTracks

		virtual bool GetAudioTrackFormat(int32 TrackIndex, int32 FormatIndex, FMediaAudioTrackFormat& OutFormat) const override
		{
			return false;
		}

		virtual int32 GetNumTracks(EMediaTrackType TrackType) const override
		{
			return (TrackType == EMediaTrackType::Video) ? 1 : 0;
		}

		virtual int32 GetNumTrackFormats(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return (TrackType == EMediaTrackType::Video && TrackIndex == 0) ? 1 : 0;
		}

		virtual int32 GetSelectedTrack(EMediaTrackType TrackType) const override
		{
			return (TrackType == EMediaTrackType::Video) ? 0 : INDEX_NONE;
		}

		virtual FText GetTrackDisplayName(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return FText::GetEmpty();
		}

		virtual int32 GetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return (TrackType == EMediaTrackType::Video && TrackIndex == 0) ? 0 : INDEX_NONE;
		}

		virtual FString GetTrackLanguage(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return FString();
		}

		virtual FString GetTrackName(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return FString();
		}

		virtual bool GetVideoTrackFormat(int32 TrackIndex, int32 FormatIndex, FMediaVideoTrackFormat& OutFormat) const override
		{
			if (TrackIndex != 0 || FormatIndex != 0)
			{
				return false;
			}
			OutFormat.Dim = FIntPoint(640, 360);
			OutFormat.FrameRate = 24.0f;
			OutFormat.FrameRates = TRange<float>(24.0f);
			OutFormat.TypeName = TEXT("FakeFormat");
			return true;
		}

		virtual bool SelectTrack(EMediaTrackType TrackType, int32 TrackIndex) override
		{
			return TrackType == EMediaTrackType::Video && TrackIndex == 0;
		}

		virtual bool SetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex, int32 FormatIndex) override
		{
			return false;
		}

	private:

		FGuid PluginGuid;
		FMediaSamples Samples;
		FString Url;
	};

	/** Creates FFakePlaybackInfoPlayer for FakeUrl and refuses everything else. */
	class FFakePlaybackInfoPlayerFactory : public IMediaPlayerFactory
	{
	public:

		FFakePlaybackInfoPlayerFactory()
			: Guid(FGuid::NewGuid())
		{
			Platforms.Add(FString(FPlatformProperties::IniPlatformName()));
		}

		virtual bool CanPlayUrl(const FString& Url, const IMediaOptions* Options, TArray<FText>* OutWarnings, TArray<FText>* OutErrors) const override
		{
			return Url == FakeUrl;
		}

		virtual int32 GetPlayabilityConfidenceScore(const FString& Url, const IMediaOptions* Options, TArray<FText>* OutWarnings, TArray<FText>* OutErrors) const override
		{
			return Url == FakeUrl ? 100 : 0;
		}

		virtual TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> CreatePlayer(IMediaEventSink& EventSink) override
		{
			return MakeShared<FFakePlaybackInfoPlayer, ESPMode::ThreadSafe>(Guid);
		}

		virtual FText GetDisplayName() const override
		{
			return FText::FromName(FakePlayerName);
		}

		virtual FName GetPlayerName() const override
		{
			return FakePlayerName;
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
			return false;
		}

	private:

		FGuid Guid;
		TArray<FString> Platforms;
	};

	/**
	 * Holds the opens of one facade back until SubmitPendingOpen, as a lifecycle manager that waits for resources does.
	 * Passes everything about other players on to the delegate it replaced, if any.
	 */
	class FDeferringLifecycleManagerDelegate : public IMediaPlayerLifecycleManagerDelegate
	{
	public:

		FDeferringLifecycleManagerDelegate(const FMediaPlayerFacade& InFacade, IMediaPlayerLifecycleManagerDelegate* InPreviousDelegate)
			: Facade(&InFacade)
			, PreviousDelegate(InPreviousDelegate)
		{
		}

		virtual bool OnMediaPlayerOpen(IControlRef Control, IOpenRequestRef OpenRequest) override
		{
			if (Control.IsValid() && Control->GetFacade().Get() == Facade)
			{
				InstanceIDs.Add(Control->GetMediaPlayerInstanceID());
				PendingControl = MoveTemp(Control);
				PendingOpenRequest = MoveTemp(OpenRequest);
				return true;
			}
			return PreviousDelegate && PreviousDelegate->OnMediaPlayerOpen(MoveTemp(Control), MoveTemp(OpenRequest));
		}

		virtual void OnMediaPlayerCreated(IControlRef Control) override
		{
			if (IMediaPlayerLifecycleManagerDelegate* Delegate = GetDelegateFor(Control))
			{
				Delegate->OnMediaPlayerCreated(MoveTemp(Control));
			}
		}

		virtual void OnMediaPlayerCreateFailed(IControlRef Control) override
		{
			if (IMediaPlayerLifecycleManagerDelegate* Delegate = GetDelegateFor(Control))
			{
				Delegate->OnMediaPlayerCreateFailed(MoveTemp(Control));
			}
		}

		virtual void OnMediaPlayerClosed(IControlRef Control) override
		{
			if (IMediaPlayerLifecycleManagerDelegate* Delegate = GetDelegateFor(Control))
			{
				Delegate->OnMediaPlayerClosed(MoveTemp(Control));
			}
		}

		virtual void OnMediaPlayerDestroyed(IControlRef Control) override
		{
			if (IMediaPlayerLifecycleManagerDelegate* Delegate = GetDelegateFor(Control))
			{
				Delegate->OnMediaPlayerDestroyed(MoveTemp(Control));
			}
		}

		virtual void OnMediaPlayerResourcesReleased(IControlRef Control, uint32 ResourceFlags) override
		{
			if (IMediaPlayerLifecycleManagerDelegate* Delegate = GetDelegateFor(Control))
			{
				Delegate->OnMediaPlayerResourcesReleased(MoveTemp(Control), ResourceFlags);
			}
		}

		bool HasPendingOpen() const
		{
			return PendingControl.IsValid() && PendingOpenRequest.IsValid();
		}

		bool SubmitPendingOpen()
		{
			const IControlRef Control = MoveTemp(PendingControl);
			return Control.IsValid() && Control->SubmitOpenRequest(MoveTemp(PendingOpenRequest));
		}

	private:

		/** The previous delegate for another player's notification, null for the test facade's own. */
		IMediaPlayerLifecycleManagerDelegate* GetDelegateFor(const IControlRef& Control) const
		{
			// By instance ID: the facade can already be gone when its player is reported destroyed.
			const bool bIsTestPlayer = Control.IsValid() && InstanceIDs.Contains(Control->GetMediaPlayerInstanceID());
			return bIsTestPlayer ? nullptr : PreviousDelegate;
		}

		const FMediaPlayerFacade* Facade;
		IMediaPlayerLifecycleManagerDelegate* PreviousDelegate;
		TSet<uint64> InstanceIDs;
		IControlRef PendingControl;
		IOpenRequestRef PendingOpenRequest;
	};

	/** Runs Call in a script frame, as a Python or MCP call does, and returns the errors it raised. */
	FString CaptureRaisedErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	const FMediaPlaybackInfoRow* FindRow(const TArray<FMediaPlaybackInfoSection>& Sections, const FString& Title, const FString& Label)
	{
		for (const FMediaPlaybackInfoSection& Section : Sections)
		{
			if (Section.Title == Title)
			{
				return Section.Rows.FindByPredicate([&Label](const FMediaPlaybackInfoRow& Row) { return Row.Label == Label; });
			}
		}
		return nullptr;
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaPlayerPlaybackInfoTest, "System.Media.Assets.MediaPlayer.PlaybackInfo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FMediaPlayerPlaybackInfoTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::PlaybackInfo;

	IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media");
	if (!MediaModule)
	{
		AddError(TEXT("The Media module is not loaded."));
		return false;
	}

	FFakePlaybackInfoPlayerFactory Factory;
	MediaModule->RegisterPlayerFactory(Factory);

	UMediaPlayer* MediaPlayer = NewObject<UMediaPlayer>(GetTransientPackage());
	UStreamMediaSource* Source = NewObject<UStreamMediaSource>(GetTransientPackage());
	Source->StreamUrl = FakeUrl;

	// A raise is also logged, so each is declared to keep the run free of unexpected errors.
	AddExpectedErrorPlain(TEXT("has no media open"), EAutomationExpectedErrorFlags::Contains, 4);

	FString RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetPlaybackStats(); });
	TestTrue(TEXT("Without open media, GetPlaybackStats raises"), RaisedErrors.Contains(TEXT("has no media open")));
	RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetPlaybackInfo(); });
	TestTrue(TEXT("Without open media, GetPlaybackInfo raises"), RaisedErrors.Contains(TEXT("has no media open")));

	// Opened without a lifecycle manager, so none can defer the open past the factory's lifetime. The facade only reports
	// to the manager that was set when it opened, so restoring it right away is safe.
	IMediaPlayerLifecycleManagerDelegate* PreviousDelegate = MediaModule->GetPlayerLifecycleManagerDelegate();
	MediaModule->SetPlayerLifecycleManagerDelegate(nullptr);
	const bool bOpened = MediaPlayer->OpenSource(Source);
	MediaModule->SetPlayerLifecycleManagerDelegate(PreviousDelegate);

	if (!bOpened || MediaPlayer->GetPlayerName() != FakePlayerName)
	{
		AddError(TEXT("The fake player did not open the fake URL."));
	}
	else
	{
		TestTrue(TEXT("The video track can be selected"), MediaPlayer->SelectTrack(EMediaPlayerTrack::Video, 0));

		FMediaPlayerPlaybackStats Stats;
		RaisedErrors = CaptureRaisedErrors([MediaPlayer, &Stats]() { Stats = MediaPlayer->GetPlaybackStats(); });
		TestTrue(TEXT("GetPlaybackStats raises nothing with media open"), RaisedErrors.IsEmpty());
		TestEqual(TEXT("Nothing is delivered before playback"), Stats.DeliveredVideoFrameRate, 0.0f);
		TestEqual(TEXT("Nothing is dropped before playback"), Stats.TotalDroppedVideoFrames, int64(0));
		TestEqual(TEXT("Nothing is starved before playback"), Stats.TotalStarvedVideoFrames, int64(0));

		TArray<FMediaPlaybackInfoSection> Sections;
		RaisedErrors = CaptureRaisedErrors([MediaPlayer, &Sections]() { Sections = MediaPlayer->GetPlaybackInfo(); });
		TestTrue(TEXT("GetPlaybackInfo raises nothing with media open"), RaisedErrors.IsEmpty());

		// The facade's sections come first, then the player's; there is no Audio section without an audio track.
		TArray<FString> Titles;
		for (const FMediaPlaybackInfoSection& Section : Sections)
		{
			Titles.Add(Section.Title);
		}
		TestEqual(TEXT("Sections"), FString::Join(Titles, TEXT(", ")), FString::Printf(TEXT("Playback, Video, %s"), *FakeSectionTitle));

		const FMediaPlaybackInfoRow* FormatRow = FindRow(Sections, TEXT("Video"), TEXT("Format"));
		const FMediaPlaybackInfoRow* DecoderRow = FindRow(Sections, TEXT("Video"), TEXT("Decoder"));
		const FMediaPlaybackInfoRow* FrameRateRow = FindRow(Sections, TEXT("Video"), TEXT("FPS"));
		const FMediaPlaybackInfoRow* PlayerRow = FindRow(Sections, FakeSectionTitle, TEXT("Fake"));
		if (FormatRow == nullptr || DecoderRow == nullptr || FrameRateRow == nullptr || PlayerRow == nullptr)
		{
			AddError(TEXT("A row is missing: Video Format, Decoder or FPS, or the player's own row."));
		}
		else
		{
			TestEqual(TEXT("Format is the video track's size and type"), FormatRow->Value, FString(TEXT("640x360 FakeFormat")));
			TestEqual(TEXT("Decoder is the player's video decoder"), DecoderRow->Value, FString(TEXT("FakeDecoder")));
			TestEqual(TEXT("FPS is delivered of source"), FrameRateRow->Value, FString(TEXT("0.00 of 24.00")));
			TestEqual(TEXT("A stopped player is not flagged"), FrameRateRow->Status, EMediaPlaybackInfoStatus::Normal);
			TestEqual(TEXT("The player's row keeps its value"), PlayerRow->Value, FString(TEXT("1")));
			TestEqual(TEXT("The player's row keeps its status"), PlayerRow->Status, EMediaPlaybackInfoStatus::Warning);
		}

		MediaPlayer->Close();
		RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetPlaybackStats(); });
		TestTrue(TEXT("After Close, GetPlaybackStats raises"), RaisedErrors.Contains(TEXT("has no media open")));
		RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetPlaybackInfo(); });
		TestTrue(TEXT("After Close, GetPlaybackInfo raises"), RaisedErrors.Contains(TEXT("has no media open")));
	}

	// The facade keeps the fake player until garbage collection and finds its name through the factory, so retire it before the factory goes.
	MediaPlayer->CleanUpBeforeDestroy();
	MediaPlayer->MarkAsGarbage();
	MediaModule->UnregisterPlayerFactory(Factory);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaPlayerDeferredOpenPlaybackInfoTest, "System.Media.Assets.MediaPlayer.DeferredOpenPlaybackInfo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FMediaPlayerDeferredOpenPlaybackInfoTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::PlaybackInfo;

	IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media");
	if (!MediaModule)
	{
		AddError(TEXT("The Media module is not loaded."));
		return false;
	}

	FFakePlaybackInfoPlayerFactory Factory;
	MediaModule->RegisterPlayerFactory(Factory);

	// A facade without a media player, as code that drives the facade directly uses it. Released before the delegate is
	// restored, so the destruction is reported to the delegate that saw the opens.
	IMediaPlayerLifecycleManagerDelegate* PreviousDelegate = MediaModule->GetPlayerLifecycleManagerDelegate();
	{
		TSharedPtr<FMediaPlayerFacade, ESPMode::ThreadSafe> Facade = MakeShared<FMediaPlayerFacade, ESPMode::ThreadSafe>(nullptr);
		FDeferringLifecycleManagerDelegate Delegate(*Facade, PreviousDelegate);
		MediaModule->SetPlayerLifecycleManagerDelegate(&Delegate);

		// The second open reuses the player the first one created.
		for (const TCHAR* Open : { TEXT("First open"), TEXT("Reopen") })
		{
			if (!Facade->Open(FakeUrl, nullptr) || !Delegate.HasPendingOpen())
			{
				AddError(FString::Printf(TEXT("%s: the lifecycle manager did not get the open to defer."), Open));
				break;
			}

			// Readable while the open waits, with no player yet or with the previous media closed.
			TArray<FMediaPlaybackInfoSection> PendingSections;
			Facade->GetPlaybackInfo(PendingSections);
			const FMediaPlayerPlaybackStats PendingStats = Facade->GetPlaybackStats();
			TestEqual(FString::Printf(TEXT("%s: nothing is dropped while the open waits"), Open), PendingStats.TotalDroppedVideoFrames, int64(0));
			TestEqual(FString::Printf(TEXT("%s: nothing is starved while the open waits"), Open), PendingStats.TotalStarvedVideoFrames, int64(0));

			if (!Delegate.SubmitPendingOpen() || Facade->GetPlayerName() != FakePlayerName)
			{
				AddError(FString::Printf(TEXT("%s: the fake player did not open when the deferred open was submitted."), Open));
				break;
			}

			const FMediaPlayerPlaybackStats Stats = Facade->GetPlaybackStats();
			TestEqual(FString::Printf(TEXT("%s: nothing is delivered before playback"), Open), Stats.DeliveredVideoFrameRate, 0.0f);
			TestEqual(FString::Printf(TEXT("%s: nothing is dropped before playback"), Open), Stats.TotalDroppedVideoFrames, int64(0));
			TestEqual(FString::Printf(TEXT("%s: nothing is starved before playback"), Open), Stats.TotalStarvedVideoFrames, int64(0));

			TestTrue(FString::Printf(TEXT("%s: the video track can be selected"), Open), Facade->SelectTrack(EMediaTrackType::Video, 0));
			TArray<FMediaPlaybackInfoSection> Sections;
			Facade->GetPlaybackInfo(Sections);
			TestTrue(FString::Printf(TEXT("%s: the Video section has the delivered frame rate"), Open), FindRow(Sections, TEXT("Video"), TEXT("FPS")) != nullptr);
			TestTrue(FString::Printf(TEXT("%s: the player's section follows"), Open), FindRow(Sections, FakeSectionTitle, TEXT("Fake")) != nullptr);
		}

		// An open registers the facade with the media ticker, which pins it while ticking it on its own thread. Unregistered,
		// and released once such a tick let go of it, so the facade is destroyed here, on the game thread.
		Facade->Close();
		MediaModule->GetTicker().RemoveTickable(Facade.ToSharedRef());
		const double WaitEndSeconds = FPlatformTime::Seconds() + 5.0;
		while (Facade.GetSharedReferenceCount() > 1 && FPlatformTime::Seconds() < WaitEndSeconds)
		{
			FPlatformProcess::Sleep(0.001f);
		}
		TestEqual(TEXT("The media ticker released the facade"), Facade.GetSharedReferenceCount(), 1);
		Facade.Reset();

		MediaModule->SetPlayerLifecycleManagerDelegate(PreviousDelegate);
	}

	MediaModule->UnregisterPlayerFactory(Factory);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
