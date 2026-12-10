// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProperties.h"
#include "IMediaCache.h"
#include "IMediaClock.h"
#include "IMediaClockDriver.h"
#include "IMediaControls.h"
#include "IMediaEventSink.h"
#include "IMediaModule.h"
#include "IMediaPlayer.h"
#include "IMediaPlayerFactory.h"
#include "IMediaTextureSample.h"
#include "IMediaTracks.h"
#include "IMediaView.h"
#include "Math/Color.h"
#include "Math/RangeSet.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaSamples.h"
#include "MediaSoundComponent.h"
#include "MediaTexture.h"
#include "Misc/App.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "RenderingThread.h"
#include "StreamMediaSource.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"


// Sink wiring as Fortnite uses it: UMediaTexture::SetMediaPlayer and UpdateResource, UMediaSoundComponent::SetMediaPlayer,
// AddClockSink, RemoveClockSink and UpdatePlayer (contract 7 of the media validation contracts).
namespace UE::MediaAssets::Tests::SinkWiring
{
	/** No real player plug-in accepts this scheme, so only the fake factory can open it. */
	const FString FakeUrl(TEXT("mediasinkwiringtest://clip"));
	const FName FakePlayerName(TEXT("MediaSinkWiringTestPlayer"));

	/** A solid frame in a CPU buffer, as a player without GPU output delivers it. */
	class FFakeVideoSample : public IMediaTextureSample
	{
	public:

		FFakeVideoSample(const FIntPoint& InDim, const FTimespan& InTime, const FTimespan& InDuration)
			: Dim(InDim)
			, Time(InTime)
			, Duration(InDuration)
		{
			Pixels.Init(FColor::Red, InDim.X * InDim.Y);
		}

		virtual const void* GetBuffer() override
		{
			return Pixels.GetData();
		}

		virtual FIntPoint GetDim() const override
		{
			return Dim;
		}

		virtual FTimespan GetDuration() const override
		{
			return Duration;
		}

		virtual EMediaTextureSampleFormat GetFormat() const override
		{
			return EMediaTextureSampleFormat::CharBGRA;
		}

		virtual FIntPoint GetOutputDim() const override
		{
			return Dim;
		}

		virtual uint32 GetStride() const override
		{
			return Dim.X * sizeof(FColor);
		}

		virtual FRHITexture* GetTexture() const override
		{
			return nullptr;
		}

		virtual FMediaTimeStamp GetTime() const override
		{
			return FMediaTimeStamp(Time);
		}

		virtual bool IsCacheable() const override
		{
			return false;
		}

		virtual bool IsOutputSrgb() const override
		{
			return true;
		}

	private:

		TArray<FColor> Pixels;
		FIntPoint Dim;
		FTimespan Time;
		FTimespan Duration;
	};

	/**
	 * A player that opens the fake URL, delivers the frames it is given and counts how often it is asked for its time. With
	 * V2 timing it is paused and accepts a block on range, so the facade delivers the frame in that range.
	 */
	class FFakeSinkPlayer
		: public IMediaPlayer
		, public IMediaCache
		, public IMediaControls
		, public IMediaTracks
		, public IMediaView
	{
	public:

		FFakeSinkPlayer(IMediaEventSink& InEventSink, const FGuid& InPluginGuid, bool bInUsePlaybackTimingV2)
			: EventSink(InEventSink)
			, PluginGuid(InPluginGuid)
			, bUsePlaybackTimingV2(bInUsePlaybackTimingV2)
		{
		}

		void AddVideoFrame(const FIntPoint& InDim, const FTimespan& InTime, const FTimespan& InDuration)
		{
			Samples.AddVideo(MakeShared<FFakeVideoSample, ESPMode::ThreadSafe>(InDim, InTime, InDuration));
		}

		// IMediaPlayer

		using IMediaPlayer::Open;

		virtual void Close() override
		{
			if (!Url.IsEmpty())
			{
				Url.Empty();
				EventSink.ReceiveMediaEvent(EMediaEvent::MediaClosed);
			}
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
			EventSink.ReceiveMediaEvent(EMediaEvent::TracksChanged);
			EventSink.ReceiveMediaEvent(EMediaEvent::MediaOpened);
			return true;
		}

		virtual bool Open(const TSharedRef<FArchive, ESPMode::ThreadSafe>& Archive, const FString& OriginalUrl, const IMediaOptions* Options) override
		{
			return false;
		}

		virtual bool GetPlayerFeatureFlag(EFeatureFlag Flag) const override
		{
			return (Flag == EFeatureFlag::UsePlaybackTimingV2 && bUsePlaybackTimingV2) || Flag == EFeatureFlag::AllowShutdownOnClose;
		}

		// IMediaControls

		virtual bool CanControl(EMediaControl Control) const override
		{
			// The facade picks frames by block on range only for a player that can block on a fetch.
			return Control == EMediaControl::BlockOnFetch && bUsePlaybackTimingV2;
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
			// Paused, as a player shows its frames before playback starts.
			return Url.IsEmpty() ? EMediaState::Closed : (bUsePlaybackTimingV2 ? EMediaState::Paused : EMediaState::Stopped);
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
			++NumGetTimeCalls;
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
			return 0;
		}

		virtual int32 GetNumTrackFormats(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return 0;
		}

		virtual int32 GetSelectedTrack(EMediaTrackType TrackType) const override
		{
			return INDEX_NONE;
		}

		virtual FText GetTrackDisplayName(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return FText::GetEmpty();
		}

		virtual int32 GetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex) const override
		{
			return INDEX_NONE;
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
			return false;
		}

		virtual bool SelectTrack(EMediaTrackType TrackType, int32 TrackIndex) override
		{
			return false;
		}

		virtual bool SetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex, int32 FormatIndex) override
		{
			return false;
		}

		mutable int32 NumGetTimeCalls = 0;

	private:

		IMediaEventSink& EventSink;
		FGuid PluginGuid;
		bool bUsePlaybackTimingV2;
		FMediaSamples Samples;
		FString Url;
	};

	/** Creates FFakeSinkPlayer for FakeUrl and refuses everything else. Keeps the last player it created. */
	class FFakeSinkPlayerFactory : public IMediaPlayerFactory
	{
	public:

		explicit FFakeSinkPlayerFactory(bool bInUsePlaybackTimingV2)
			: Guid(FGuid::NewGuid())
			, bUsePlaybackTimingV2(bInUsePlaybackTimingV2)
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
			LastPlayer = MakeShared<FFakeSinkPlayer, ESPMode::ThreadSafe>(EventSink, Guid, bUsePlaybackTimingV2);
			return LastPlayer;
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

		TSharedPtr<FFakeSinkPlayer, ESPMode::ThreadSafe> LastPlayer;

	private:

		FGuid Guid;
		bool bUsePlaybackTimingV2;
		TArray<FString> Platforms;
	};

	/** Registers the fake factory and opens a UMediaPlayer on the fake URL; tears both down in the right order. */
	class FOpenFakePlayer
	{
	public:

		FOpenFakePlayer(FAutomationTestBase& InTest, bool bInUsePlaybackTimingV2)
			: MediaModule(FModuleManager::LoadModulePtr<IMediaModule>("Media"))
			, Factory(bInUsePlaybackTimingV2)
		{
			if (MediaModule == nullptr)
			{
				InTest.AddError(TEXT("The Media module is not loaded."));
				return;
			}

			// A lifecycle manager may defer the open, while these tests need the fake player as soon as OpenSource returns.
			if (MediaModule->GetPlayerLifecycleManagerDelegate() != nullptr)
			{
				InTest.AddInfo(TEXT("A media player lifecycle manager is installed: skipped, it may defer the fake player's open."));
				MediaModule = nullptr;
				bSkipped = true;
				return;
			}

			MediaModule->RegisterPlayerFactory(Factory);
			MediaPlayer.Reset(NewObject<UMediaPlayer>(GetTransientPackage()));
			UStreamMediaSource* Source = NewObject<UStreamMediaSource>(GetTransientPackage());
			Source->StreamUrl = FakeUrl;
			if (!MediaPlayer->OpenSource(Source) || !Factory.LastPlayer.IsValid())
			{
				InTest.AddError(TEXT("The fake player did not open the fake URL."));
				return;
			}
			bIsOpen = true;
		}

		~FOpenFakePlayer()
		{
			if (MediaModule == nullptr)
			{
				return;
			}

			// The facade keeps the fake player until garbage collection and finds its name through the factory, so
			// retire it before the factory goes.
			if (MediaPlayer.IsValid())
			{
				MediaPlayer->CleanUpBeforeDestroy();
				MediaPlayer->MarkAsGarbage();
			}
			MediaModule->UnregisterPlayerFactory(Factory);
		}

		IMediaModule* MediaModule;
		FFakeSinkPlayerFactory Factory;
		TStrongObjectPtr<UMediaPlayer> MediaPlayer;
		bool bIsOpen = false;
		bool bSkipped = false;
	};

	/** One engine frame of the global clock, as the engine loop runs it. */
	void TickGlobalClock(IMediaModule& InMediaModule)
	{
		InMediaModule.TickPreEngine();
		InMediaModule.TickPostEngine();
		InMediaModule.TickPostRender();
	}

	void TickAllStages(IMediaClockDriver& InDriver)
	{
		InDriver.TickInput();
		InDriver.TickFetch();
		InDriver.TickRender();
		InDriver.TickOutput();
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaSinkWiringTextureTest, "System.Media.Assets.SinkWiring.Texture", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FMediaSinkWiringTextureTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::SinkWiring;

	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("Rendering is off: a media texture renders no frames to check."));
		return true;
	}

	// The block on range picks the frame the facade delivers, whatever the player's own timing.
	FOpenFakePlayer Open(*this, /*bInUsePlaybackTimingV2*/ true);
	if (!Open.bIsOpen)
	{
		return Open.bSkipped;
	}
	UMediaPlayer* MediaPlayer = Open.MediaPlayer.Get();
	FFakeSinkPlayer& FakePlayer = *Open.Factory.LastPlayer;
	const FTimespan FrameDuration = FTimespan::FromSeconds(1.0 / 30.0);

	TStrongObjectPtr<UMediaTexture> MediaTexture(NewObject<UMediaTexture>(GetTransientPackage()));
	MediaTexture->SetMediaPlayer(MediaPlayer);
	MediaTexture->UpdateResource();

	// No clock assigned: the global clock brings the texture its player's frame. The size reaches the texture from the
	// render thread, so a second frame reads it.
	MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>(FTimespan::Zero(), FrameDuration));
	FakePlayer.AddVideoFrame(FIntPoint(64, 32), FTimespan::Zero(), FrameDuration);
	for (int32 Frame = 0; Frame < 2; ++Frame)
	{
		TickGlobalClock(*Open.MediaModule);
		FlushRenderingCommands();
	}
	TestEqual(TEXT("On the global clock, the texture gets its player's frame (width)"), MediaTexture->GetSurfaceWidth(), 64.0f);
	TestEqual(TEXT("On the global clock, the texture gets its player's frame (height)"), MediaTexture->GetSurfaceHeight(), 32.0f);

	// A local clock: the texture takes its player's clock when it attaches, and only that clock brings it the next frame.
	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> Driver = UE::Media::CreateClock();
	MediaPlayer->SetMediaClock(Driver->GetClock());
	MediaTexture->SetMediaPlayer(MediaPlayer);
	MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>(FrameDuration, FrameDuration * 2));
	FakePlayer.AddVideoFrame(FIntPoint(128, 64), FrameDuration, FrameDuration);
	for (int32 Frame = 0; Frame < 2; ++Frame)
	{
		TickGlobalClock(*Open.MediaModule);
		FlushRenderingCommands();
	}
	TestEqual(TEXT("The global clock no longer brings frames to a texture whose player has a clock of its own"), MediaTexture->GetSurfaceWidth(), 64.0f);
	for (int32 Frame = 0; Frame < 2; ++Frame)
	{
		TickAllStages(*Driver);
		FlushRenderingCommands();
	}
	TestEqual(TEXT("The player's clock brings the texture the frame (width)"), MediaTexture->GetSurfaceWidth(), 128.0f);
	TestEqual(TEXT("The player's clock brings the texture the frame (height)"), MediaTexture->GetSurfaceHeight(), 64.0f);

	MediaTexture->SetMediaPlayer(nullptr);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaSinkWiringSoundComponentTest, "System.Media.Assets.SinkWiring.SoundComponent", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)


bool FMediaSinkWiringSoundComponentTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::SinkWiring;

	// A V1 player: its facade asks it for the time, so each UpdatePlayer that the sound component's clock sink runs on a
	// tick reads the player's time once. No world or audio device is needed.
	FOpenFakePlayer Open(*this, /*bInUsePlaybackTimingV2*/ false);
	if (!Open.bIsOpen)
	{
		return Open.bSkipped;
	}
	UMediaPlayer* MediaPlayer = Open.MediaPlayer.Get();
	FFakeSinkPlayer& FakePlayer = *Open.Factory.LastPlayer;
	IMediaModule& MediaModule = *Open.MediaModule;

	auto CountTimeReads = [&FakePlayer](TFunctionRef<void()> InTick)
	{
		const int32 Before = FakePlayer.NumGetTimeCalls;
		InTick();
		return FakePlayer.NumGetTimeCalls - Before;
	};
	auto TickGlobalInput = [&MediaModule]() { MediaModule.TickPreEngine(); };

	TStrongObjectPtr<UMediaSoundComponent> SoundComponent(NewObject<UMediaSoundComponent>(GetTransientPackage()));
	SoundComponent->SetMediaPlayer(MediaPlayer);

	// No clock assigned: AddClockSink puts the component on the global clock, which ticks it; RemoveClockSink takes it off.
	const int32 GlobalWithoutSink = CountTimeReads(TickGlobalInput);
	SoundComponent->AddClockSink();
	TestEqual(TEXT("AddClockSink puts the component on the global clock, which ticks it"), CountTimeReads(TickGlobalInput), GlobalWithoutSink + 1);
	SoundComponent->RemoveClockSink();
	TestEqual(TEXT("RemoveClockSink takes the component off the global clock"), CountTimeReads(TickGlobalInput), GlobalWithoutSink);

	// A local clock: SetMediaPlayer moves a registered component to its player's clock.
	SoundComponent->AddClockSink();
	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> Driver = UE::Media::CreateClock();
	MediaPlayer->SetMediaClock(Driver->GetClock());
	SoundComponent->SetMediaPlayer(MediaPlayer);
	auto TickLocalInput = [&Driver]() { Driver->TickInput(); };
	const int32 LocalWithSink = CountTimeReads(TickLocalInput);
	TestEqual(TEXT("After SetMediaPlayer, the global clock no longer ticks the component or its player"), CountTimeReads(TickGlobalInput), 0);
	SoundComponent->RemoveClockSink();
	TestEqual(TEXT("SetMediaPlayer moves the component to its player's clock, which ticks it"), LocalWithSink, CountTimeReads(TickLocalInput) + 1);

	SoundComponent->SetMediaPlayer(nullptr);
	return true;
}


#endif // WITH_DEV_AUTOMATION_TESTS
