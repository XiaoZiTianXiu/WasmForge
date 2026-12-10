// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProperties.h"
#include "IMediaCache.h"
#include "IMediaControls.h"
#include "IMediaModule.h"
#include "IMediaPlayer.h"
#include "IMediaPlayerFactory.h"
#include "IMediaTracks.h"
#include "IMediaView.h"
#include "Math/IntPoint.h"
#include "Math/RangeSet.h"
#include "MediaPlayer.h"
#include "MediaSamples.h"
#include "Misc/Guid.h"
#include "Misc/Variant.h"
#include "Modules/ModuleManager.h"
#include "StreamMediaSource.h"
#include "Templates/Function.h"
#include "UObject/Package.h"


namespace UE::MediaAssets::Tests::MediaInfo
{
	/** No real player plugin accepts this scheme, so only the fake factory can open it. */
	const FString FakeUrl(TEXT("mediainfotest://clip"));
	const FName FakePlayerName(TEXT("MediaInfoTestPlayer"));

	const FName UInt8Name(TEXT("MediaInfoTestUInt8"));
	const FName NameValueName(TEXT("MediaInfoTestName"));
	const FName UInt64Name(TEXT("MediaInfoTestUInt64"));
	const FName FloatName(TEXT("MediaInfoTestFloat"));
	const FName MissingName(TEXT("MediaInfoTestMissing"));

	/** A player that opens anything and answers GetMediaInfo from a fixed map. */
	class FFakeInfoPlayer
		: public IMediaPlayer
		, public IMediaCache
		, public IMediaControls
		, public IMediaTracks
		, public IMediaView
	{
	public:

		FFakeInfoPlayer(const FGuid& InPluginGuid, const TMap<FName, FVariant>& InInfo)
			: PluginGuid(InPluginGuid)
			, Info(InInfo)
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
			const FVariant* Value = Info.Find(InfoName);
			return Value ? *Value : FVariant();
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
			return FTimespan::Zero();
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

	private:

		FGuid PluginGuid;
		TMap<FName, FVariant> Info;
		FMediaSamples Samples;
		FString Url;
	};

	/** Creates FFakeInfoPlayer for FakeUrl and refuses everything else. */
	class FFakeInfoPlayerFactory : public IMediaPlayerFactory
	{
	public:

		explicit FFakeInfoPlayerFactory(const TMap<FName, FVariant>& InInfo)
			: Guid(FGuid::NewGuid())
			, Info(InInfo)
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
			return MakeShared<FFakeInfoPlayer, ESPMode::ThreadSafe>(Guid, Info);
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
		TMap<FName, FVariant> Info;
		TArray<FString> Platforms;
	};

	/** Runs Call in a script frame, as a Python or MCP call does, and returns the errors it raised. */
	FString CaptureRaisedErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaPlayerMediaInfoTest, "System.Media.Assets.MediaPlayer.MediaInfo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FMediaPlayerMediaInfoTest::RunTest(const FString& Parameters)
{
	using namespace UE::MediaAssets::Tests::MediaInfo;

	// The listed names are the common information names
	const TArray<FName> Names = UMediaPlayer::ListMediaInfoNames();
	TestEqual(TEXT("Seven common names"), Names.Num(), 7);
	TestTrue(TEXT("Lists SourceNumMips"), Names.Contains(UMediaPlayer::MediaInfoNameSourceNumMips.Resolve()));
	TestTrue(TEXT("Lists SourceNumTiles"), Names.Contains(UMediaPlayer::MediaInfoNameSourceNumTiles.Resolve()));
	TestTrue(TEXT("Lists StartTimecodeValue"), Names.Contains(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve()));
	TestTrue(TEXT("Lists StartTimecodeFrameRate"), Names.Contains(UMediaPlayer::MediaInfoNameStartTimecodeFrameRate.Resolve()));
	TestTrue(TEXT("Lists KeyframeInterval"), Names.Contains(UMediaPlayer::MediaInfoNameKeyframeInterval.Resolve()));
	TestTrue(TEXT("Lists VideoDecoderProvider"), Names.Contains(UMediaPlayer::MediaInfoNameVideoDecoderProvider.Resolve()));
	TestTrue(TEXT("Lists AudioDecoderProvider"), Names.Contains(UMediaPlayer::MediaInfoNameAudioDecoderProvider.Resolve()));

	IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media");
	if (!MediaModule)
	{
		AddError(TEXT("The Media module is not loaded."));
		return false;
	}

	TMap<FName, FVariant> Info;
	Info.Add(UMediaPlayer::MediaInfoNameVideoDecoderProvider.Resolve(), FVariant(FString(TEXT("FakeDecoder"))));
	Info.Add(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve(), FVariant(FString(TEXT("01:00:00:00"))));
	Info.Add(UMediaPlayer::MediaInfoNameSourceNumMips.Resolve(), FVariant(int32(5)));
	Info.Add(UMediaPlayer::MediaInfoNameSourceNumTiles.Resolve(), FVariant(FIntPoint(4, 2)));
	Info.Add(UInt8Name, FVariant(uint8(7)));
	Info.Add(NameValueName, FVariant(FName(TEXT("FakeName"))));
	Info.Add(UInt64Name, FVariant(MAX_uint64));
	Info.Add(FloatName, FVariant(1.5f));

	FFakeInfoPlayerFactory Factory(Info);
	MediaModule->RegisterPlayerFactory(Factory);

	UMediaPlayer* MediaPlayer = NewObject<UMediaPlayer>(GetTransientPackage());
	UStreamMediaSource* Source = NewObject<UStreamMediaSource>(GetTransientPackage());
	Source->StreamUrl = FakeUrl;

	// A raise is also logged, so each is declared to keep the run free of unexpected errors.
	AddExpectedErrorPlain(TEXT("has no media open"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("InfoName is None"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("is not available from MediaInfoTestPlayer"), EAutomationExpectedErrorFlags::Contains, 2);

	FString RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetMediaInfoValue(UMediaPlayer::MediaInfoNameVideoDecoderProvider.Resolve()); });
	TestTrue(TEXT("Without open media, the getter raises"), RaisedErrors.Contains(TEXT("has no media open")));

	if (!MediaPlayer->OpenSource(Source) || MediaPlayer->GetPlayerName() != FakePlayerName)
	{
		AddError(TEXT("The fake player did not open the fake URL."));
	}
	else
	{
		// Success paths: the variant comes back as the player stored it, whatever its type
		TMap<FName, FVariant> Values;
		RaisedErrors = CaptureRaisedErrors([MediaPlayer, &Info, &Values]()
			{
				for (const TPair<FName, FVariant>& Pair : Info)
				{
					Values.Add(Pair.Key, MediaPlayer->GetMediaInfoValue(Pair.Key));
				}
			});
		TestTrue(TEXT("Reading available information raises nothing"), RaisedErrors.IsEmpty());
		for (const TPair<FName, FVariant>& Pair : Info)
		{
			const FVariant* Value = Values.Find(Pair.Key);
			TestTrue(FString::Printf(TEXT("'%s' comes back unchanged"), *Pair.Key.ToString()), Value && *Value == Pair.Value);
		}

		TestEqual(TEXT("GetMediaInfo still returns the raw value"), MediaPlayer->GetMediaInfo(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve()).GetValue<FString>(), FString(TEXT("01:00:00:00")));

		// Raise paths
		RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetMediaInfoValue(NAME_None); });
		TestTrue(TEXT("A None name raises"), RaisedErrors.Contains(TEXT("InfoName is None")));

		RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetMediaInfoValue(MissingName); });
		TestTrue(TEXT("An unknown name raises"), RaisedErrors.Contains(TEXT("'MediaInfoTestMissing' is not available from MediaInfoTestPlayer")));

		RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetMediaInfoValue(UMediaPlayer::MediaInfoNameKeyframeInterval.Resolve()); });
		TestTrue(TEXT("A name the player does not answer raises"), RaisedErrors.Contains(TEXT("'KeyframeInterval' is not available")));

		MediaPlayer->Close();
		RaisedErrors = CaptureRaisedErrors([MediaPlayer]() { MediaPlayer->GetMediaInfoValue(UMediaPlayer::MediaInfoNameVideoDecoderProvider.Resolve()); });
		TestTrue(TEXT("After Close, the getter raises"), RaisedErrors.Contains(TEXT("has no media open")));
	}

	// The facade keeps the fake player until garbage collection and finds its name through the factory, so retire it before the factory goes.
	MediaPlayer->CleanUpBeforeDestroy();
	MediaPlayer->MarkAsGarbage();
	MediaModule->UnregisterPlayerFactory(Factory);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
