// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "HAL/PlatformTLS.h"
#include "IMediaCache.h"
#include "IMediaClock.h"
#include "IMediaClockDriver.h"
#include "IMediaClockSink.h"
#include "IMediaControls.h"
#include "IMediaEventSink.h"
#include "IMediaModule.h"
#include "IMediaPlayer.h"
#include "IMediaPlayerFactory.h"
#include "IMediaPlayerLifecycleManager.h"
#include "IMediaTracks.h"
#include "IMediaView.h"
#include "Math/RangeSet.h"
#include "MediaAssetsPrivate.h"
#include "MediaClockBinding.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaSamples.h"
#include "Misc/Guid.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "StreamMediaSource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"


namespace UE::MediaAssets::Tests::MediaClock
{
	/** No real player plug-in accepts this scheme, so only the fake factory can open it. */
	const FString FakeUrl(TEXT("mediaclocktest://clip"));
	const FName FakePlayerName(TEXT("MediaClockTestPlayer"));

	/** Records every tick it receives, in order. */
	class FProbeSink : public IMediaClockSink
	{
	public:
		struct FCall
		{
			TCHAR Stage;
			FTimespan DeltaTime;
			FTimespan Timecode;
		};

		virtual void TickInput(FTimespan DeltaTime, FTimespan Timecode) override
		{
			Calls.Add({TEXT('I'), DeltaTime, Timecode});
			if (OnTickInput)
			{
				OnTickInput();
			}
		}

		virtual void TickFetch(FTimespan DeltaTime, FTimespan Timecode) override
		{
			Calls.Add({TEXT('F'), DeltaTime, Timecode});
		}

		virtual void TickRender(FTimespan DeltaTime, FTimespan Timecode) override
		{
			Calls.Add({TEXT('R'), DeltaTime, Timecode});
		}

		virtual void TickOutput(FTimespan DeltaTime, FTimespan Timecode) override
		{
			Calls.Add({TEXT('O'), DeltaTime, Timecode});
		}

		/** The stages received so far, e.g. "IFRO". */
		FString GetStages() const
		{
			FString Stages;
			for (const FCall& Call : Calls)
			{
				Stages.AppendChar(Call.Stage);
			}
			return Stages;
		}

		TArray<FCall> Calls;

		/** Runs inside TickInput. */
		TFunction<void()> OnTickInput;
	};

	void TickAllStages(IMediaClockDriver& InDriver)
	{
		InDriver.TickInput();
		InDriver.TickFetch();
		InDriver.TickRender();
		InDriver.TickOutput();
	}

	/** A V2-timing player that opens the fake URL, raises the usual events and counts the ticks it receives. */
	class FFakeClockPlayer
		: public IMediaPlayer
		, public IMediaCache
		, public IMediaControls
		, public IMediaTracks
		, public IMediaView
	{
	public:

		FFakeClockPlayer(IMediaEventSink& InEventSink, const FGuid& InPluginGuid)
			: EventSink(InEventSink)
			, PluginGuid(InPluginGuid)
		{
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
			if (bFailOpen)
			{
				return false;
			}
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
			return Flag == EFeatureFlag::UsePlaybackTimingV2 || Flag == EFeatureFlag::AllowShutdownOnClose;
		}

		virtual void TickInput(FTimespan DeltaTime, FTimespan Timecode) override
		{
			++NumTickInputs;
			LastDeltaTime = DeltaTime;
			LastTimecode = Timecode;

			// Players flush their sample queues on the thread that ticks them, e.g. when selecting tracks while opening.
			if (bFlushSamplesInTick)
			{
				Samples.FlushSamples();
				LastFlushThreadId = FPlatformTLS::GetCurrentThreadId();
			}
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

		int32 NumTickInputs = 0;
		FTimespan LastDeltaTime;
		FTimespan LastTimecode;
		bool bFlushSamplesInTick = false;
		uint32 LastFlushThreadId = 0;
		bool bFailOpen = false;

	private:

		IMediaEventSink& EventSink;
		FGuid PluginGuid;
		FMediaSamples Samples;
		FString Url;
	};

	/** Creates FFakeClockPlayer for FakeUrl and refuses everything else. Keeps the last player it created. */
	class FFakeClockPlayerFactory : public IMediaPlayerFactory
	{
	public:

		FFakeClockPlayerFactory()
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
			LastPlayer = MakeShared<FFakeClockPlayer, ESPMode::ThreadSafe>(EventSink, Guid);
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

		TSharedPtr<FFakeClockPlayer, ESPMode::ThreadSafe> LastPlayer;

	private:

		FGuid Guid;
		TArray<FString> Platforms;
	};

	/** Registers the fake factory and opens a UMediaPlayer on the fake URL; tears both down in the right order. */
	class FOpenFakePlayer
	{
	public:

		FOpenFakePlayer(FAutomationTestBase& InTest)
			: MediaModule(FModuleManager::LoadModulePtr<IMediaModule>("Media"))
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
		FFakeClockPlayerFactory Factory;
		TStrongObjectPtr<UMediaPlayer> MediaPlayer;
		bool bIsOpen = false;
		bool bSkipped = false;
	};
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaClockDriverTest, "System.Media.Clock.Driver", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)


bool FMediaClockDriverTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::MediaClock;

	IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media");
	if (MediaModule == nullptr)
	{
		AddError(TEXT("The Media module is not loaded."));
		return false;
	}

	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> DriverA = UE::Media::CreateClock();
	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> DriverB = UE::Media::CreateClock();
	const TSharedRef<IMediaClock, ESPMode::ThreadSafe> ClockA = DriverA->GetClock();
	const TSharedRef<IMediaClock, ESPMode::ThreadSafe> ClockB = DriverB->GetClock();

	TestTrue(TEXT("Each CreateClock returns a new clock"), ClockA != ClockB);
	TestTrue(TEXT("A created clock is not the global clock"), ClockA != UE::Media::GetGlobalClock());
	TestTrue(TEXT("GetGlobalClock is the module's global clock"), UE::Media::GetGlobalClock().Get() == &MediaModule->GetClock());
	TestFalse(TEXT("A new clock is not locked to a time code"), ClockA->IsTimecodeLocked());

	const TSharedRef<FProbeSink, ESPMode::ThreadSafe> SinkA = MakeShared<FProbeSink, ESPMode::ThreadSafe>();
	const TSharedRef<FProbeSink, ESPMode::ThreadSafe> SinkB = MakeShared<FProbeSink, ESPMode::ThreadSafe>();
	ClockA->AddSink(SinkA);
	ClockB->AddSink(SinkB);

	// First step: no previous time code, so no delta.
	DriverA->UpdateTimecode(FTimespan::FromSeconds(10.0), false);
	TickAllStages(*DriverA);
	TestEqual(TEXT("Sinks receive the stages in order"), SinkA->GetStages(), FString(TEXT("IFRO")));
	if (SinkA->Calls.Num() == 4)
	{
		TestEqual(TEXT("The first delta is zero"), SinkA->Calls[0].DeltaTime, FTimespan::Zero());
		TestEqual(TEXT("Sinks receive the time code"), SinkA->Calls[3].Timecode, FTimespan::FromSeconds(10.0));
	}
	TestEqual(TEXT("Ticking one clock does not tick another"), SinkB->Calls.Num(), 0);

	// The delta is the difference from the previous time code, so a driver steps by advancing it.
	DriverA->UpdateTimecode(FTimespan::FromSeconds(10.5), true);
	TickAllStages(*DriverA);
	if (SinkA->Calls.Num() == 8)
	{
		TestEqual(TEXT("The delta is the time code step"), SinkA->Calls[4].DeltaTime, FTimespan::FromSeconds(0.5));
		TestEqual(TEXT("Sinks receive the new time code"), SinkA->Calls[7].Timecode, FTimespan::FromSeconds(10.5));
	}
	TestTrue(TEXT("The locked flag reaches the clock"), ClockA->IsTimecodeLocked());
	TestEqual(TEXT("GetTimecode reflects the driver"), ClockA->GetTimecode(), FTimespan::FromSeconds(10.5));

	DriverB->UpdateTimecode(FTimespan::FromSeconds(3.0), false);
	TickAllStages(*DriverB);
	TestEqual(TEXT("The other clock ticks its own sinks"), SinkB->GetStages(), FString(TEXT("IFRO")));
	TestEqual(TEXT("... and not the first clock's"), SinkA->Calls.Num(), 8);

	// A removed sink stops being ticked from the next stage on.
	ClockA->RemoveSink(SinkA);
	TickAllStages(*DriverA);
	TestEqual(TEXT("A removed sink is not ticked"), SinkA->Calls.Num(), 8);

	// Clocks hold their sinks weakly: a sink released without being removed is dropped.
	{
		TSharedPtr<FProbeSink, ESPMode::ThreadSafe> TransientSink = MakeShared<FProbeSink, ESPMode::ThreadSafe>();
		ClockB->AddSink(TransientSink.ToSharedRef());
		TransientSink.Reset();
	}
	TickAllStages(*DriverB);
	TestEqual(TEXT("A released sink is skipped without affecting the others"), SinkB->Calls.Num(), 8);

	ClockB->RemoveSink(SinkB);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaClockSinkBindingTest, "System.Media.Clock.SinkBinding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)


bool FMediaClockSinkBindingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::MediaClock;

	IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media");
	if (MediaModule == nullptr)
	{
		AddError(TEXT("The Media module is not loaded."));
		return false;
	}

	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> DriverA = UE::Media::CreateClock();
	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> DriverB = UE::Media::CreateClock();
	const TSharedRef<FProbeSink, ESPMode::ThreadSafe> Sink = MakeShared<FProbeSink, ESPMode::ThreadSafe>();

	// Destruction unbinds.
	{
		FMediaClockSinkBinding Binding(DriverA->GetClock(), Sink);
		TestTrue(TEXT("A new binding is bound"), Binding.IsBound());
		TestTrue(TEXT("It reports its clock"), Binding.GetClock() == DriverA->GetClock());
		TestTrue(TEXT("It reports its sink"), Binding.GetSink() == Sink);
		DriverA->TickInput();
		TestEqual(TEXT("A bound sink is ticked"), Sink->Calls.Num(), 1);
	}
	DriverA->TickInput();
	TestEqual(TEXT("Destroying the binding removes the sink"), Sink->Calls.Num(), 1);

	// Bind replaces the previous registration.
	FMediaClockSinkBinding Binding;
	TestFalse(TEXT("A default binding is unbound"), Binding.IsBound());
	Binding.Bind(DriverA->GetClock(), Sink);
	Binding.Bind(DriverB->GetClock(), Sink);
	DriverA->TickInput();
	TestEqual(TEXT("Rebinding removes the sink from the old clock"), Sink->Calls.Num(), 1);
	DriverB->TickInput();
	TestEqual(TEXT("... and adds it to the new one"), Sink->Calls.Num(), 2);

	// Moving transfers the registration.
	FMediaClockSinkBinding Moved(MoveTemp(Binding));
	TestFalse(TEXT("The moved-from binding is unbound"), Binding.IsBound());
	TestTrue(TEXT("The moved-to binding is bound"), Moved.IsBound());
	DriverB->TickInput();
	TestEqual(TEXT("The sink stays registered across the move"), Sink->Calls.Num(), 3);

	FMediaClockSinkBinding Assigned;
	Assigned.Bind(DriverA->GetClock(), Sink);
	Assigned = MoveTemp(Moved);
	DriverA->TickInput();
	TestEqual(TEXT("Move assignment releases the previous registration"), Sink->Calls.Num(), 3);
	DriverB->TickInput();
	TestEqual(TEXT("... and takes over the moved one"), Sink->Calls.Num(), 4);
	Assigned.Unbind();
	TestFalse(TEXT("Unbind leaves the binding unbound"), Assigned.IsBound());
	DriverB->TickInput();
	TestEqual(TEXT("Unbind removes the sink"), Sink->Calls.Num(), 4);

	// A local clock can die before a sink bound to it.
	{
		TSharedPtr<IMediaClockDriver, ESPMode::ThreadSafe> DriverC = UE::Media::CreateClock();
		FMediaClockSinkBinding Outlives(DriverC->GetClock(), Sink);
		DriverC.Reset();
		TestFalse(TEXT("A binding whose clock died is unbound"), Outlives.IsBound());
		TestFalse(TEXT("... and has no clock"), Outlives.GetClock().IsValid());
		Outlives.Unbind();
	}

	// Unbinding from inside a tick takes effect at the next stage.
	FMediaClockSinkBinding SelfRemoving(DriverA->GetClock(), Sink);
	Sink->OnTickInput = [&SelfRemoving]()
	{
		SelfRemoving.Unbind();
	};
	Sink->Calls.Reset();
	TickAllStages(*DriverA);
	TestEqual(TEXT("A sink unbinding itself in TickInput is not ticked in the following stages"), Sink->GetStages(), FString(TEXT("I")));
	Sink->OnTickInput = nullptr;

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaClockPlayerFollowsClockTest, "System.Media.Clock.PlayerFollowsClock", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)


bool FMediaClockPlayerFollowsClockTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::MediaClock;

	FOpenFakePlayer Open(*this);
	if (!Open.bIsOpen)
	{
		return Open.bSkipped;
	}
	UMediaPlayer* MediaPlayer = Open.MediaPlayer.Get();
	FFakeClockPlayer& FakePlayer = *Open.Factory.LastPlayer;
	const TSharedPtr<IMediaClock, ESPMode::ThreadSafe> GlobalClock = UE::Media::GetGlobalClock();

	TestFalse(TEXT("A player has no local clock by default"), MediaPlayer->GetMediaClock().IsValid());
	TestTrue(TEXT("By default a player runs on the global clock"), MediaPlayer->GetPlayerFacade()->ResolveMediaClock() == GlobalClock);
	TestTrue(TEXT("Objects without a player run on the global clock"), UE::MediaAssets::Private::ResolveClock(nullptr) == GlobalClock);

	TSharedPtr<IMediaClockDriver, ESPMode::ThreadSafe> DriverA = UE::Media::CreateClock();
	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> DriverB = UE::Media::CreateClock();
	TSharedPtr<IMediaClock, ESPMode::ThreadSafe> ClockA = DriverA->GetClock();
	const TSharedPtr<IMediaClock, ESPMode::ThreadSafe> ClockB = DriverB->GetClock();

	MediaPlayer->SetMediaClock(ClockA);
	TestTrue(TEXT("The assigned clock is reported"), MediaPlayer->GetMediaClock() == ClockA);
	TestTrue(TEXT("The player resolves to it"), MediaPlayer->GetPlayerFacade()->ResolveMediaClock() == ClockA);
	TestTrue(TEXT("Objects following the player resolve to it"), UE::MediaAssets::Private::ResolveClock(MediaPlayer) == ClockA);

	// The player plug-in is ticked by the assigned clock, with that clock's time.
	DriverA->UpdateTimecode(FTimespan::FromSeconds(1.0), true);
	DriverA->TickInput();
	TestEqual(TEXT("The assigned clock ticks the player"), FakePlayer.NumTickInputs, 1);
	DriverA->UpdateTimecode(FTimespan::FromSeconds(1.25), true);
	DriverA->TickInput();
	TestEqual(TEXT("The player receives the clock's time code"), FakePlayer.LastTimecode, FTimespan::FromSeconds(1.25));
	TestEqual(TEXT("The player receives the clock's delta"), FakePlayer.LastDeltaTime, FTimespan::FromSeconds(0.25));
	DriverB->TickInput();
	TestEqual(TEXT("Another clock does not tick the player"), FakePlayer.NumTickInputs, 2);

	// Assigning another clock moves the player.
	MediaPlayer->SetMediaClock(ClockB);
	DriverA->TickInput();
	TestEqual(TEXT("The previous clock no longer ticks the player"), FakePlayer.NumTickInputs, 2);
	DriverB->TickInput();
	TestEqual(TEXT("The new clock ticks the player"), FakePlayer.NumTickInputs, 3);

	// A player that was unregistered stays unregistered when given a clock.
	MediaPlayer->UnregisterWithMediaModule();
	MediaPlayer->SetMediaClock(ClockA);
	DriverA->TickInput();
	DriverB->TickInput();
	TestEqual(TEXT("Assigning a clock does not register an unregistered player"), FakePlayer.NumTickInputs, 3);
	MediaPlayer->RegisterWithMediaModule();
	DriverA->TickInput();
	TestEqual(TEXT("Registering puts it on its assigned clock"), FakePlayer.NumTickInputs, 4);

	// The player keeps its clock alive once the owner lets go of the driver.
	const TWeakPtr<IMediaClock, ESPMode::ThreadSafe> WeakClockA = ClockA;
	ClockA.Reset();
	DriverA.Reset();
	TestTrue(TEXT("The player keeps its clock after the driver is released"), WeakClockA.IsValid() && MediaPlayer->GetMediaClock() == WeakClockA.Pin());

	// No clock means the global clock again.
	MediaPlayer->SetMediaClock(nullptr);
	TestFalse(TEXT("Clearing the clock removes it"), MediaPlayer->GetMediaClock().IsValid());
	TestTrue(TEXT("The player is back on the global clock"), MediaPlayer->GetPlayerFacade()->ResolveMediaClock() == GlobalClock);
	DriverB->TickInput();
	TestEqual(TEXT("A local clock no longer ticks it"), FakePlayer.NumTickInputs, 4);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaClockTickedOffGameThreadTest, "System.Media.Clock.TickedOffGameThread", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)


bool FMediaClockTickedOffGameThreadTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::MediaClock;

	if (!FPlatformProcess::SupportsMultithreading())
	{
		AddInfo(TEXT("No multithreading: there is no other thread to tick the clock from."));
		return true;
	}

	FOpenFakePlayer Open(*this);
	if (!Open.bIsOpen)
	{
		return Open.bSkipped;
	}
	UMediaPlayer* MediaPlayer = Open.MediaPlayer.Get();
	FFakeClockPlayer& FakePlayer = *Open.Factory.LastPlayer;
	const TSharedRef<FMediaPlayerFacade, ESPMode::ThreadSafe> Facade = MediaPlayer->GetPlayerFacade();

	// The single-owner setup a local clock ticked off the game thread needs: clock assigned and events broadcast on
	// the ticking thread, before that thread starts.
	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> Driver = UE::Media::CreateClock();
	MediaPlayer->SetMediaClock(Driver->GetClock());
	Facade->SetAreEventsSafeForAnyThread(true);
	FakePlayer.bFlushSamplesInTick = true;

	struct FEventRecord
	{
		EMediaEvent Event;
		uint32 ThreadId;
	};
	FCriticalSection EventsLock;
	TArray<FEventRecord> Events;
	const FDelegateHandle EventHandle = Facade->OnMediaEvent().AddLambda([&EventsLock, &Events](EMediaEvent InEvent)
	{
		FScopeLock Lock(&EventsLock);
		Events.Add({InEvent, FPlatformTLS::GetCurrentThreadId()});
	});

	auto TickOnWorker = [&Driver](int32 InNumSteps)
	{
		uint32 WorkerThreadId = 0;
		Async(EAsyncExecution::Thread, [&Driver, &WorkerThreadId, InNumSteps]()
		{
			WorkerThreadId = FPlatformTLS::GetCurrentThreadId();
			for (int32 Step = 0; Step < InNumSteps; ++Step)
			{
				Driver->UpdateTimecode(FTimespan::FromSeconds(Step), true);
				TickAllStages(*Driver);
			}
		}).Wait();
		return WorkerThreadId;
	};

	auto WasRaisedOn = [&EventsLock, &Events](EMediaEvent InEvent, uint32 InThreadId)
	{
		FScopeLock Lock(&EventsLock);
		return Events.ContainsByPredicate([InEvent, InThreadId](const FEventRecord& Record)
		{
			return Record.Event == InEvent && Record.ThreadId == InThreadId;
		});
	};

	const uint32 OpenThreadId = TickOnWorker(3);
	TestNotEqual(TEXT("The worker is not the game thread"), OpenThreadId, static_cast<uint32>(GGameThreadId));
	TestEqual(TEXT("The worker ticks the player"), FakePlayer.NumTickInputs, 3);
	TestTrue(TEXT("TracksChanged is handled on the ticking thread"), WasRaisedOn(EMediaEvent::TracksChanged, OpenThreadId));
	TestTrue(TEXT("MediaOpened is handled on the ticking thread"), WasRaisedOn(EMediaEvent::MediaOpened, OpenThreadId));
	TestEqual(TEXT("The player's sample queue is flushed on the ticking thread"), FakePlayer.LastFlushThreadId, OpenThreadId);

	// Closed from the game thread, as an owner does once it has stopped ticking. The close event then reaches the
	// ticking thread, which must leave destroying the player to the game thread.
	FakePlayer.bFlushSamplesInTick = false;
	MediaPlayer->Close();
	const uint32 CloseThreadId = TickOnWorker(1);
	TestTrue(TEXT("MediaClosed is handled on the ticking thread"), WasRaisedOn(EMediaEvent::MediaClosed, CloseThreadId));
	TestTrue(TEXT("The player is not destroyed off the game thread"), Facade->GetPlayer().IsValid());
	MediaPlayer->Close();
	TestFalse(TEXT("The game thread's next Close destroys it"), Facade->GetPlayer().IsValid());

	Facade->OnMediaEvent().Remove(EventHandle);
	Facade->SetAreEventsSafeForAnyThread(false);
	MediaPlayer->SetMediaClock(nullptr);
	return true;
}


namespace UE::MediaAssets::Tests::MediaClock
{
	/** Defers the next open until it's submitted, as a lifecycle manager that queues opens does. */
	class FDeferringLifecycleManager : public IMediaPlayerLifecycleManagerDelegate
	{
	public:
		virtual bool OnMediaPlayerOpen(IControlRef InControl, IOpenRequestRef InOpenRequest) override
		{
			Control = InControl;
			OpenRequest = InOpenRequest;
			return true;
		}

		virtual void OnMediaPlayerCreated(IControlRef InControl) override {}
		virtual void OnMediaPlayerCreateFailed(IControlRef InControl) override {}
		virtual void OnMediaPlayerClosed(IControlRef InControl) override {}
		virtual void OnMediaPlayerDestroyed(IControlRef InControl) override {}
		virtual void OnMediaPlayerResourcesReleased(IControlRef InControl, uint32 InResourceFlags) override {}

		bool Submit()
		{
			return Control.IsValid() && Control->SubmitOpenRequest(MoveTemp(OpenRequest));
		}

	private:
		IControlRef Control;
		IOpenRequestRef OpenRequest;
	};
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaClockDeferredReuseTest, "System.Media.Clock.DeferredReuseAfterOffThreadClose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMediaClockDeferredReuseTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::MediaClock;

	if (!FPlatformProcess::SupportsMultithreading())
	{
		AddInfo(TEXT("No multithreading: there is no other thread to tick the clock from."));
		return true;
	}

	FOpenFakePlayer Open(*this);
	if (!Open.bIsOpen)
	{
		return Open.bSkipped;
	}
	UMediaPlayer* MediaPlayer = Open.MediaPlayer.Get();
	const TSharedRef<FMediaPlayerFacade, ESPMode::ThreadSafe> Facade = MediaPlayer->GetPlayerFacade();
	const TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> Driver = UE::Media::CreateClock();
	MediaPlayer->SetMediaClock(Driver->GetClock());
	Facade->SetAreEventsSafeForAnyThread(true);

	auto TickOnWorker = [&Driver]()
	{
		Async(EAsyncExecution::Thread, [&Driver]()
		{
			TickAllStages(*Driver);
		}).Wait();
	};
	TickOnWorker();

	// Reopened on the game thread with the open deferred: the previous session closes, and its close event reaches the
	// ticking thread before the open is submitted, which reuses the player.
	FDeferringLifecycleManager Manager;
	Open.MediaModule->SetPlayerLifecycleManagerDelegate(&Manager);
	const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> FirstPlayer = Facade->GetPlayer();
	UStreamMediaSource* Source = NewObject<UStreamMediaSource>(GetTransientPackage());
	Source->StreamUrl = FakeUrl;
	TestTrue(TEXT("The reopen is deferred"), MediaPlayer->OpenSource(Source));
	TickOnWorker();
	TestTrue(TEXT("The deferred open is submitted"), Manager.Submit());
	Open.MediaModule->SetPlayerLifecycleManagerDelegate(nullptr);
	TestTrue(TEXT("The submitted open reuses the player"), FirstPlayer.IsValid() && Facade->GetPlayer() == FirstPlayer);

	MediaPlayer->Close();
	TestTrue(TEXT("Closing the reopened session closes the player rather than destroying it"), Facade->GetPlayer() == FirstPlayer);

	// The same, but the reused player fails to open: the destroy its previous close left still happens.
	Open.MediaModule->SetPlayerLifecycleManagerDelegate(&Manager);
	Open.Factory.LastPlayer->bFailOpen = true;
	TestTrue(TEXT("The failing reopen is deferred"), MediaPlayer->OpenSource(Source));
	TickOnWorker();
	Manager.Submit();
	TestTrue(TEXT("The reused player fails to open"), Facade->GetUrl().IsEmpty());
	Open.MediaModule->SetPlayerLifecycleManagerDelegate(nullptr);
	MediaPlayer->Close();
	TestFalse(TEXT("The next Close destroys the player whose reopen failed"), Facade->GetPlayer().IsValid());

	Facade->SetAreEventsSafeForAnyThread(false);
	MediaPlayer->SetMediaClock(nullptr);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
