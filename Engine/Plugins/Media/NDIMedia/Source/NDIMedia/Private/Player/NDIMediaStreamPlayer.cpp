// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaStreamPlayer.h"

#include "CaptureCardMediaSource.h"
#include "IMediaEventSink.h"
#include "IMediaOptions.h"
#include "MediaIOCoreAudioSampleBase.h"
#include "MediaIOCoreBinarySampleBase.h"
#include "MediaIOCoreDeinterlacer.h"
#include "MediaIOCoreEncodeTime.h"
#include "MediaIOCoreSamples.h"
#include "MediaIOCoreTextureSampleBase.h"
#include "MediaIOCoreTextureSampleConverter.h"
#include "NDIMediaLog.h"
#include "NDIMediaModule.h"
#include "NDIMediaSource.h"
#include "NDIMediaSourceOptions.h"
#include "NDIMediaTextureSample.h"
#include "NDIMediaTextureSampleConverter.h"
#include "NDISourceName.h"
#include "NDIStreamReceiver.h"
#include "NDIStreamReceiverManager.h"
#include "OpenColorIORendering.h"
#include "Containers/StaticArray.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/ThreadSafeCounter64.h"
#include "Misc/ScopeLock.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stats/Stats.h"
#include "UObject/SoftObjectPath.h"
#include "XmlFile.h"

#include "NDIMediaHdrValidation.h"

#if WITH_EDITOR
#include "EngineAnalytics.h"
#endif

#define LOCTEXT_NAMESPACE "NDIMediaPlayer"

DECLARE_CYCLE_STAT(TEXT("NDIMedia Player Receive Video Frame"), STAT_NDIMedia_PlayerReceiveVideoFrame, STATGROUP_Media);
DECLARE_CYCLE_STAT(TEXT("NDIMedia Player Receive Audio Frame"), STAT_NDIMedia_PlayerReceiveAudioFrame, STATGROUP_Media);

static TAutoConsoleVariable<bool> CVarNDIUseCaptureThread(
	TEXT("NDIMediaReceiver.UseCaptureThread"),
	true,
	TEXT("Receive NDI video, audio and metadata on a thread of each player instead of the game thread. Not used with frame sync. ")
	TEXT("Note: need to restart the streams for this cvar to take effect."),
	ECVF_Default);

static TAutoConsoleVariable<bool> CVarNDIUseRuntimeFrameBuffers(
	TEXT("NDIMediaReceiver.UseRuntimeFrameBuffers"),
	true,
	TEXT("Show received NDI video frames from the buffers the NDI runtime delivered them in, instead of copies. ")
	TEXT("Frame sync, Burn Frame Timecode and fields of interleaved frames always copy."),
	ECVF_Default);

class FNDIMediaTextureSamplePool : public TMediaObjectPool<FNDIMediaTextureSample>
{};

/**
 * Implements a media audio sample for NDIMedia
 */
class FNDIMediaAudioSample : public FMediaIOCoreAudioSampleBase
{
	using Super = FMediaIOCoreAudioSampleBase;

public:
};

class FNDIMediaAudioSamplePool : public TMediaObjectPool<FNDIMediaAudioSample>
{};

/*
 * Implements a pool for NDI binary sample objects. 
 */
class FNDIMediaBinarySamplePool : public TMediaObjectPool<FMediaIOCoreBinarySampleBase> { };

namespace UE::NDIMediaStreamPlayer::Private
{
	struct FParsedNdiColorInfo
	{
		TOptional<UE::Color::EEncoding> Encoding;
		TOptional<UE::Color::FColorSpace> ColorSpace;
	};

#if NDI_MEDIA_HDR_VALIDATION_TEST
	static FThreadSafeCounter64 GHdrValidationFrameCounter(0);
#endif

	/** Records that Just-In-Time Rendering picked InSample, which releases a second field held back after it. */
	void MarkPickedToRender(const TSharedPtr<FMediaIOCoreTextureSampleBase>& InSample)
	{
		if (InSample)
		{
			static_cast<FNDIMediaTextureSample*>(InSample.Get())->bPickedToRender = true;
		}
	}

	const FXmlNode* FindNodeByTagRecursive(const FXmlNode* InNode, const FString& InTag)
	{
		if (!InNode)
		{
			return nullptr;
		}

		if (InNode->GetTag().Equals(InTag, ESearchCase::IgnoreCase))
		{
			return InNode;
		}

		for (const FXmlNode* ChildNode : InNode->GetChildrenNodes())
		{
			if (const FXmlNode* FoundNode = FindNodeByTagRecursive(ChildNode, InTag))
			{
				return FoundNode;
			}
		}

		return nullptr;
	}

	FString GetAttributeValueCaseInsensitive(const FXmlNode& InNode, const TCHAR* InAttributeName)
	{
		for (const FXmlAttribute& Attribute : InNode.GetAttributes())
		{
			if (Attribute.GetTag().Equals(InAttributeName, ESearchCase::IgnoreCase))
			{
				return Attribute.GetValue();
			}
		}

		return FString();
	}

	template <uint32 NumAttributes>
	FString GetFirstAttributeValueCaseInsensitive(const FXmlNode& InNode, const TStaticArray<const TCHAR*, NumAttributes>& InAttributeNames)
	{
		for (const TCHAR* AttributeName : InAttributeNames)
		{
			const FString Value = GetAttributeValueCaseInsensitive(InNode, AttributeName);
			if (!Value.IsEmpty())
			{
				return Value;
			}
		}

		return FString();
	}

	TOptional<UE::Color::EEncoding> ParseEncodingValue(const FString& InValue)
	{
		const FString Value = InValue.ToLower();

		if (Value.Contains(TEXT("hlg")))
		{
			return UE::Color::EEncoding::HLG;
		}

		// NDI docs spell the PQ transfer as "bt_2100_pq"; st2084/smpte2084 are the SMPTE-style spellings.
		if (Value.Contains(TEXT("2100_pq"))
			|| Value.Contains(TEXT("st2084"))
			|| Value.Contains(TEXT("st_2084"))
			|| Value.Contains(TEXT("smpte2084")))
		{
			return UE::Color::EEncoding::ST2084;
		}

		if (Value.Contains(TEXT("srgb"))
			|| Value.Contains(TEXT("709"))
			|| Value.Contains(TEXT("1886"))
			|| Value.Contains(TEXT("gamma")))
		{
			return UE::Color::EEncoding::sRGB;
		}

		return {};
	}

	TOptional<UE::Color::FColorSpace> ParseColorSpaceValue(const FString& InValue)
	{
		const FString Value = InValue.ToLower();

		if (Value.Contains(TEXT("2020")) || Value.Contains(TEXT("2100")))
		{
			return UE::Color::FColorSpace::GetRec2020();
		}

		if (Value.Contains(TEXT("709")) || Value.Contains(TEXT("srgb")))
		{
			return UE::Color::FColorSpace::GetSRGB();
		}

		return {};
	}

	TOptional<FParsedNdiColorInfo> ParseNdiColorInfo(const FString& InMetadata)
	{
		// NDI HDR metadata reference:
		// https://docs.ndi.video/all/developing-with-ndi/sdk/hdr
		if (!InMetadata.Contains(TEXT("ndi_color_info"), ESearchCase::IgnoreCase))
		{
			return {};
		}

		FXmlFile XmlFile(InMetadata, EConstructMethod::ConstructFromBuffer);
		if (!XmlFile.IsValid())
		{
			// Some senders emit metadata XML fragments. Wrap them into a synthetic root and parse again.
			const FString WrappedMetadata = FString::Printf(TEXT("<root>%s</root>"), *InMetadata);
			if (!XmlFile.LoadFile(WrappedMetadata, EConstructMethod::ConstructFromBuffer))
			{
				return {};
			}
		}

		const FXmlNode* RootNode = XmlFile.GetRootNode();
		const FXmlNode* ColorInfoNode = FindNodeByTagRecursive(RootNode, TEXT("ndi_color_info"));
		if (!ColorInfoNode)
		{
			return {};
		}

		FParsedNdiColorInfo ParsedInfo;

		const TStaticArray<const TCHAR*, 4> TransferAttributes = { TEXT("transfer"), TEXT("eotf"), TEXT("transfer_characteristic"), TEXT("transfer_characteristics") };
		const FString TransferValue = GetFirstAttributeValueCaseInsensitive(*ColorInfoNode, TransferAttributes);
		if (!TransferValue.IsEmpty())
		{
			ParsedInfo.Encoding = ParseEncodingValue(TransferValue);
		}

		const TStaticArray<const TCHAR*, 7> PrimariesAttributes = { TEXT("primaries"), TEXT("color_primaries"), TEXT("colour_primaries"), TEXT("gamut"), TEXT("colorspace"), TEXT("color_space"), TEXT("colourspace") };
		const FString PrimariesValue = GetFirstAttributeValueCaseInsensitive(*ColorInfoNode, PrimariesAttributes);
		if (!PrimariesValue.IsEmpty())
		{
			ParsedInfo.ColorSpace = ParseColorSpaceValue(PrimariesValue);
		}

		FString MatrixValue;
		if (!ParsedInfo.ColorSpace.IsSet())
		{
			const TStaticArray<const TCHAR*, 3> MatrixAttributes = { TEXT("matrix"), TEXT("matrix_coefficients"), TEXT("matrix_coefs") };
			MatrixValue = GetFirstAttributeValueCaseInsensitive(*ColorInfoNode, MatrixAttributes);
			if (!MatrixValue.IsEmpty())
			{
				ParsedInfo.ColorSpace = ParseColorSpaceValue(MatrixValue);
			}
		}

		if (!ParsedInfo.Encoding.IsSet() && !ParsedInfo.ColorSpace.IsSet())
		{
#if NDI_MEDIA_HDR_VALIDATION_TEST
			UE_LOGF(LogNDIMedia, VeryVerbose, "[HDR-TEST] ndi_color_info found but no recognized transfer/primaries. transfer='%ls' primaries='%ls' matrix='%ls'",
				*TransferValue, *PrimariesValue, *MatrixValue);
#endif
			return {};
		}


		return ParsedInfo;
	}
}

FNDIMediaStreamPlayer::FNDIMediaStreamPlayer(IMediaEventSink& InEventSink)
	: Super(InEventSink)
	, NDIPlayerState(EMediaState::Closed)
	, NdiColorSettings(MakeShared<FNativeMediaSourceColorSettings>())
	, EventSink(InEventSink)
	, TextureSamplePool(new FNDIMediaTextureSamplePool)
	, AudioSamplePool(new FNDIMediaAudioSamplePool)
	, MetadataSamplePool(new FNDIMediaBinarySamplePool)
{}

FNDIMediaStreamPlayer::~FNDIMediaStreamPlayer()
{
	Close();

	TextureSamplePool.Reset();
	AudioSamplePool.Reset();
}

FGuid FNDIMediaStreamPlayer::GetPlayerPluginGUID() const
{
	return FNDIMediaModule::PlayerPluginGUID;
}

#if WITH_EDITOR	
void FNDIMediaStreamPlayer::OnOptionsChanged(UObject* InOptions, FPropertyChangedEvent& InPropertyChanged)
{
	if (OptionsObject == InOptions)
	{
		if (UMediaSource* InMediaSource = Cast<UMediaSource>(InOptions))
		{
			// todo: some options can possibly be modified without needing a complete reset.
			// For now, handle any options changed by restarting the player.
			{
				TGuardValue ReopenGuard(bIsReopening, true);
				Close();
				Open(InMediaSource->GetUrl(), InMediaSource);
			}
		}
	}
}
#endif


bool FNDIMediaStreamPlayer::Open(const FString& InUrl, const IMediaOptions* InOptions)
{
	if (!Super::Open(InUrl, InOptions))
	{
		return false;
	}
	FrameEvaluationType = EvaluationType;
	// Before the frame handlers are bound: a receiver shared with another object may already be capturing.
	UpdateOCIOResources();

#if WITH_EDITOR
	if (!bIsReopening)
	{
		OptionsObject = InOptions->ToUObject();
		UNDIMediaSource::OnOptionChanged.RemoveAll(this);
		UNDIMediaSource::OnOptionChanged.AddSP(this, &FNDIMediaStreamPlayer::OnOptionsChanged);
	}
#endif
	
	MaxNumVideoFrameBuffer = InOptions->GetMediaOption(UE::NDIMediaSourceOptions::MaxVideoFrameBuffer, (int64)8);
	MaxNumAudioFrameBuffer = InOptions->GetMediaOption(UE::NDIMediaSourceOptions::MaxAudioFrameBuffer, (int64)8);
	MaxNumMetadataFrameBuffer = InOptions->GetMediaOption(UE::NDIMediaSourceOptions::MaxAncillaryFrameBuffer, (int64)8);
	bEncodeTimecodeInTexel = InOptions->GetMediaOption(UE::NDIMediaSourceOptions::EncodeTimecodeInTexel, false);

	const FSoftObjectPath DeinterlacerPath(InOptions->GetMediaOption(UE::CaptureCardMediaSource::Deinterlacer, FString()));
	const UObject* DeinterlacerObject = DeinterlacerPath.ResolveObject();
	if (!DeinterlacerObject)
	{
		DeinterlaceMode = EDeinterlaceMode::Weave;
	}
	else if (DeinterlacerObject->IsA<UBlendDeinterlacer>())
	{
		DeinterlaceMode = EDeinterlaceMode::Blend;
	}
	else if (DeinterlacerObject->IsA<UDiscardDeinterlacer>())
	{
		DeinterlaceMode = EDeinterlaceMode::Discard;
	}
	else
	{
		// Other deinterlacers split whole frames and cannot take the fields NDI delivers.
		if (!DeinterlacerObject->IsA<UBobDeinterlacer>())
		{
			UE_LOGF(LogNDIMedia, Warning, "NDI input supports the Bob, Blend and Discard deinterlacers: '%ls' is not supported, Bob is used instead.", *DeinterlacerObject->GetClass()->GetName());
		}
		DeinterlaceMode = EDeinterlaceMode::Bob;
	}
	InterlaceFieldOrder = static_cast<EMediaIOInterlaceFieldOrder>(InOptions->GetMediaOption(UE::CaptureCardMediaSource::InterlaceFieldOrder, static_cast<int64>(EMediaIOInterlaceFieldOrder::TopFieldFirst)));
	{
		FScopeLock PendingFieldLock(&PendingFieldSyncContext);
		PendingFirstField.Reset();
		DeferredField.Reset();
		DeferredFirstField.Reset();
		LastVideoSampleTime = FTimespan::MinValue();
	}
	ReceivedFrameDim = FIntPoint::ZeroValue;

	// Setup our different supported channels based on source settings
	SetupSampleChannels();

	// configure format information for base class
	AudioTrackFormat.BitsPerSample = 32;
	AudioTrackFormat.NumChannels = 0;
	AudioTrackFormat.SampleRate = 44100;
	AudioTrackFormat.TypeName = FString(TEXT("PCM"));

	// Video track format is only known when the first video frame is received.
	VideoTrackFormat.Dim = FIntPoint(0, 0);

	bCaptureVideo = InOptions->GetMediaOption(UE::NDIMediaSourceOptions::CaptureVideo, true);
	bCaptureAudio = InOptions->GetMediaOption(UE::NDIMediaSourceOptions::CaptureAudio, false);
	bCaptureAncillary = InOptions->GetMediaOption(UE::NDIMediaSourceOptions::CaptureAncillary, false);
	SupportedSampleTypes = bCaptureVideo ? EMediaIOSampleType::Video : EMediaIOSampleType::None;
	SupportedSampleTypes |= bCaptureAudio ? EMediaIOSampleType::Audio : EMediaIOSampleType::None;
	SupportedSampleTypes |= bCaptureAncillary ? EMediaIOSampleType::Metadata : EMediaIOSampleType::None;
	Samples->EnableTimedDataChannels(this, SupportedSampleTypes);

	FNDISourceSettings SourceSettings;
	SourceSettings.Bandwidth = static_cast<ENDIReceiverBandwidth>(InOptions->GetMediaOption(UE::NDIMediaSourceOptions::Bandwidth, static_cast<int64>(SourceSettings.Bandwidth)));
	SourceSettings.bCaptureAudio = bCaptureAudio;
	SourceSettings.bCaptureVideo = bCaptureVideo;

	FString Scheme;
	FString Location;
	if (InUrl.Split(TEXT("://"), &Scheme, &Location, ESearchCase::CaseSensitive))
	{
		SourceSettings.SourceName = UE::NDIMedia::GetFullSourceName(Location);
	}

	// Check if the receiver is already created by another object.
	if (FNDIMediaModule* Module = FNDIMediaModule::Get())
	{
		FNDIStreamReceiverManager& StreamReceiverManager = Module->GetStreamReceiverManager();
		Receiver = StreamReceiverManager.FindReceiver(SourceSettings.SourceName);

		if (!Receiver)
		{
			Receiver = MakeShared<FNDIStreamReceiver>(FNDIMediaModule::GetNDIRuntimeLibrary());
		}
	}
	
	if (!Receiver)
	{
		UE_LOGF(LogNDIMedia, Error, "Failed to acquire NDI receiver.");
		return false;
	}
	
	// Hook into the video and audio captures
	ClearNdiColorMetadata();
	VideoReceivedHandle = Receiver->OnVideoFrameReceived.AddRaw(this, &FNDIMediaStreamPlayer::HandleVideoFrameReceived);
	AudioReceivedHandle = Receiver->OnAudioFrameReceived.AddRaw(this, &FNDIMediaStreamPlayer::HandleAudioFrameReceived);
	MetadataReceivedHandle = Receiver->OnMetaDataReceived.AddRaw(this, &FNDIMediaStreamPlayer::HandleMetaDataReceived);
	MetadataFrameReceivedHandle = Receiver->OnMetadataFrameReceived.AddRaw(this, &FNDIMediaStreamPlayer::HandleMetadataFrameReceived);

	// Control the player's state based on the receiver connecting and disconnecting
	ConnectedHandle = Receiver->OnConnected.AddLambda([this](FNDIStreamReceiver* receiver)
	{
		NDIPlayerState = EMediaState::Playing;
	});
	DisconnectedHandle = Receiver->OnDisconnected.AddLambda([this](FNDIStreamReceiver* receiver)
	{
		ClearNdiColorMetadata();
		NDIPlayerState = EMediaState::Closed;
	});

	// Get ready to connect
	CurrentState = EMediaState::Preparing;
	NDIPlayerState = EMediaState::Preparing;
	EventSink.ReceiveMediaEvent(EMediaEvent::MediaConnecting);
	
	Receiver->SetSyncTimecodeToSource(InOptions->GetMediaOption(UE::NDIMediaSourceOptions::SyncTimecodeToSource, true));

	// Start up the receiver under the player's control.
	if (!Receiver->Initialize(SourceSettings, FNDIStreamReceiver::ECaptureMode::Manual))
	{
		return false;
	}

	StartCaptureThread();
	return true;
}

void FNDIMediaStreamPlayer::Close()
{
	// Before anything the frame handlers use goes away.
	StopCaptureThread();

	NDIPlayerState = EMediaState::Closed;

#if WITH_EDITOR
	bHasRecordedSourceOpenedEvent = false;
#endif

	if (Receiver != nullptr)
	{
		// Disconnect from receiver events
		Receiver->OnVideoFrameReceived.Remove(VideoReceivedHandle);
		VideoReceivedHandle.Reset();
		Receiver->OnAudioFrameReceived.Remove(AudioReceivedHandle);
		AudioReceivedHandle.Reset();
		Receiver->OnMetaDataReceived.Remove(MetadataReceivedHandle);
		MetadataReceivedHandle.Reset();
		Receiver->OnMetadataFrameReceived.Remove(MetadataFrameReceivedHandle);
		MetadataFrameReceivedHandle.Reset();
		Receiver->OnConnected.Remove(ConnectedHandle);
		ConnectedHandle.Reset();
		Receiver->OnDisconnected.Remove(DisconnectedHandle);
		DisconnectedHandle.Reset();

		Receiver.Reset();
	}

	{
		FScopeLock PendingFieldLock(&PendingFieldSyncContext);
		PendingFirstField.Reset();
		DeferredField.Reset();
		DeferredFirstField.Reset();
		LastVideoSampleTime = FTimespan::MinValue();
	}
	TextureSamplePool->Reset();
	AudioSamplePool->Reset();
	MetadataSamplePool->Reset();
	ClearNdiColorMetadata();

#if WITH_EDITOR
	if (!bIsReopening)
	{
		OptionsObject = nullptr;
		UNDIMediaSource::OnOptionChanged.RemoveAll(this);
	}
#endif

	Super::Close();
}

FString FNDIMediaStreamPlayer::GetStats() const
{
	FString Stats;

	if (Receiver)
	{
		const FNDIMediaReceiverPerformanceData PerformanceData = Receiver->GetPerformanceData();
		Stats += FString::Printf(TEXT("Video Frames: %lld"), PerformanceData.VideoFrames);
		Stats += FString::Printf(TEXT("Dropped Video Frames: %lld"), PerformanceData.DroppedVideoFrames);
		Stats += FString::Printf(TEXT("Audio Frames: %lld"), PerformanceData.AudioFrames);
		Stats += FString::Printf(TEXT("Dropped Audio Frames: %lld"), PerformanceData.DroppedAudioFrames);
		Stats += FString::Printf(TEXT("Metadata Frames: %lld"), PerformanceData.MetadataFrames);
		Stats += FString::Printf(TEXT("Dropped Metadata Frames: %lld"), PerformanceData.DroppedMetadataFrames);
	}
	else
	{
		Stats = FString(TEXT("Receiver not available."));
	}
	return Stats;
}

void FNDIMediaStreamPlayer::TickInput(FTimespan InDeltaTime, FTimespan InTime)
{
	// Update player state
	EMediaState NewState = NDIPlayerState;

	if (NewState != CurrentState)
	{
		CurrentState = NewState;
		if (CurrentState == EMediaState::Playing)
		{
			EventSink.ReceiveMediaEvent(EMediaEvent::TracksChanged);
			EventSink.ReceiveMediaEvent(EMediaEvent::MediaOpened);
			EventSink.ReceiveMediaEvent(EMediaEvent::PlaybackResumed);
		}
		else if (NewState == EMediaState::Error)
		{
			EventSink.ReceiveMediaEvent(EMediaEvent::MediaOpenFailed);
			Close();
		}
	}

	if (CurrentState != EMediaState::Playing)
	{
		return;
	}

	TickTimeManagement();
}

bool FNDIMediaStreamPlayer::PickedSampleHasCustomConverter_RenderThread(FMediaIOCoreTextureSampleBase& InProxySample)
{
	checkSlow(IsInRenderingThread());

	// The samples may mix both kinds, as when the source changes format, so the sample rendered is picked now, once per
	// render frame and proxy.
	if (PickedSampleFrame != GFrameCounterRenderThread || PickedSampleProxy != &InProxySample)
	{
		// The same frame information as FMediaIOCorePlayerBase::JustInTimeSampleRender_RenderThread.
		FFrameInfo FrameInformation;
		FrameInformation.RequestedTimecode = InProxySample.GetTimecode().Get(FTimecode());
		FrameInformation.SampleTimespan = InProxySample.GetTime().Time;
		FrameInformation.EvaluationOffset = InProxySample.GetEvaluationOffsetInSeconds();

		PickedSample = Super::PickSampleToRender_RenderThread(FrameInformation);
		UE::NDIMediaStreamPlayer::Private::MarkPickedToRender(PickedSample);
		PickedSampleFrame = GFrameCounterRenderThread;
		PickedSampleProxy = &InProxySample;

		// The output texture is made from the proxy's size, format and encoding before the proxy is rendered.
		if (PickedSample)
		{
			InProxySample.CopyConfiguration(PickedSample);
		}
	}

	// We have to explicitly check the CustomConverter of the NDI sample.
	// We can't use GetMediaTextureSampleConverter() because it may return the JITR converter.
	const FNDIMediaTextureSample* Sample = static_cast<const FNDIMediaTextureSample*>(PickedSample.Get());
	return Sample && Sample->CustomConverter;
}

TSharedPtr<FMediaIOCoreTextureSampleBase> FNDIMediaStreamPlayer::PickSampleToRender_RenderThread(const FFrameInfo& InFrameInformation)
{
	// Render the sample the conversion was chosen for. Not kept after, so that a player that stops rendering lets it go.
	if (PickedSampleFrame == GFrameCounterRenderThread)
	{
		return MoveTemp(PickedSample);
	}
	TSharedPtr<FMediaIOCoreTextureSampleBase> Sample = Super::PickSampleToRender_RenderThread(InFrameInformation);
	UE::NDIMediaStreamPlayer::Private::MarkPickedToRender(Sample);
	return Sample;
}

void FNDIMediaStreamPlayer::TickFetch(FTimespan InDeltaTime, FTimespan InTime)
{
	Super::TickFetch(InDeltaTime, InTime);

	if (CurrentState == EMediaState::Preparing || CurrentState == EMediaState::Playing)
	{
		UpdateOCIOResources();
		ReleaseDeferredField(false);

		if (Receiver != nullptr && !CaptureThread.IsJoinable())
		{
			TGuardValue FetchingGuard(bFetchingInTickFetch, true);
			if (bCaptureAudio)
			{
				Receiver->FetchAudio(InTime);
			}
			if (bCaptureVideo)
			{
				Receiver->FetchVideo(InTime);
			}
			if (bCaptureAncillary)
			{
				// Potential improvement: limit how much metadata is processed, to avoid appearing to lock up due to a metadata flood
				while (Receiver->FetchMetadata(InTime)) {}
			}
		}
	}

	if (CurrentState == EMediaState::Playing)
	{
		// No need to lock here. That info is only used for debug information.
		AudioTrackFormat.NumChannels = NDIThreadAudioChannels;
		AudioTrackFormat.SampleRate = NDIThreadAudioSampleRate;

		if (Receiver)
		{
			VideoFrameRate = Receiver->GetCurrentFrameRate();
			VideoTrackFormat.FrameRates = TRange<float>(VideoFrameRate.AsDecimal());
			VideoTrackFormat.FrameRate = VideoFrameRate.AsDecimal();
			//VideoTrackFormat.TypeName = Configuration.Configuration.MediaMode.GetModeName().ToString();

			// Detect changes in video format.
			const FIntPoint FrameResolution = ReceivedFrameDim.load();
			if (VideoTrackFormat.Dim != FrameResolution)
			{
				VideoTrackFormat.Dim = FrameResolution;
				NotifyVideoFormatDetected();

#if WITH_EDITOR
				// Defer the source-opened analytics until we have a real resolution from the receiver.
				if (!bHasRecordedSourceOpenedEvent && VideoTrackFormat.Dim != FIntPoint::ZeroValue)
				{
					RecordSourceOpenedEvent();
					bHasRecordedSourceOpenedEvent = true;
				}
#endif
			}

			// Detect changes in frame rate settings for timed data channels.
			if (BaseSettings.FrameRate != VideoFrameRate)
			{
				BaseSettings.FrameRate = VideoFrameRate;
				SetupSampleChannels();
			}
		}

		VerifyFrameDropCount();
	}
}

void FNDIMediaStreamPlayer::HandleVideoFrameReceived(FNDIStreamReceiver* InReceiver, const NDIlib_video_frame_v2_t& InVideoFrame, const FTimespan& /*InTime*/, const TSharedPtr<FNDIReceivedVideoFrame>& InReceivedFrame)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNDIMediaStreamPlayer::HandleVideoFrameReceived);
	SCOPE_CYCLE_COUNTER(STAT_NDIMedia_PlayerReceiveVideoFrame);

	const double ArrivalSeconds = FPlatformTime::Seconds();

	// Samples are published in the order frames arrive, even when the receiver delivers them on another thread than
	// the one releasing a held back field.
	FScopeLock PublishLock(&PendingFieldSyncContext);

	// A held back second field goes out before anything newer.
	ReleaseDeferredField(true);

	if (!InReceiver)
	{
		return;
	}

	const TSharedPtr<FNDIReceivedVideoFrame> ReceivedFrame = CVarNDIUseRuntimeFrameBuffers.GetValueOnAnyThread() ? InReceivedFrame : nullptr;

#if NDI_MEDIA_HDR_VALIDATION_TEST
	const int64 FrameIndex = UE::NDIMediaStreamPlayer::Private::GHdrValidationFrameCounter.Increment();
	UE_LOGF(LogNDIMedia, VeryVerbose,
		"[HDR-TEST] VideoFrame#%lld FourCC=%ls (0x%08x) Dim=%dx%d Stride=%d MetadataAttached=%ls",
		FrameIndex,
		UE::NDIMediaStreamPlayer::Private::FourCCToString(InVideoFrame.FourCC),
		static_cast<uint32>(InVideoFrame.FourCC),
		InVideoFrame.xres,
		InVideoFrame.yres,
		InVideoFrame.line_stride_in_bytes,
		InVideoFrame.p_metadata != nullptr ? TEXT("Yes") : TEXT("No"));
#endif

	if (InVideoFrame.p_metadata != nullptr)
	{
		ApplyNdiColorMetadata(UTF8_TO_TCHAR(InVideoFrame.p_metadata));
	}

	UpdateNdiColorSettings();

	// One value, so that the game thread never pairs a field's height with a frame's.
	const bool bField = InVideoFrame.frame_format_type == NDIlib_frame_format_type_field_0 || InVideoFrame.frame_format_type == NDIlib_frame_format_type_field_1;
	ReceivedFrameDim = FIntPoint(InVideoFrame.xres, bField ? 2 * InVideoFrame.yres : InVideoFrame.yres);

	FTimecode SourceTimecode = InReceiver->GetCurrentTimecode();

	// Samples are stamped on the clock the player plays against, whichever thread fetched them.
	FTimespan SampleTime = FTimespan::FromSeconds(GetPlatformSeconds());

	if (FrameEvaluationType == EMediaIOSampleEvaluationType::Timecode)
	{
		SampleTime = SourceTimecode.ToTimespan(InReceiver->GetCurrentFrameRate());
	}

	// Metadata attached to a video frame takes that frame's time, so consumers can match it to the frame.
	if (bCaptureAncillary && InVideoFrame.p_metadata != nullptr)
	{
		AddNdiMetadataSample(InVideoFrame.p_metadata, SampleTime, SourceTimecode, InReceiver->GetCurrentFrameRate());
	}

	// Some color formats deliver interlaced video as whole frames, both fields woven line by line, instead of as fields.
	if (InVideoFrame.frame_format_type == NDIlib_frame_format_type_interleaved)
	{
		if (DeinterlaceMode == EDeinterlaceMode::Weave)
		{
			NDIlib_video_frame_v2_t WovenFrame = InVideoFrame;
			WovenFrame.frame_format_type = NDIlib_frame_format_type_progressive;
			AddVideoFrame(WovenFrame, OrderVideoSampleTime(SampleTime), SourceTimecode, ReceivedFrame);
			return;
		}

		// The other modes take its two fields, the first one first and the second one a field later. The two are stamped
		// half a field either side of the frame's arrival, so that a player ticking at the field rate finds the first one
		// due at the arrival tick and the second one at the next.
		const FFrameRate FrameRate(InVideoFrame.frame_rate_N, InVideoFrame.frame_rate_D);
		const FTimespan FieldDuration = InVideoFrame.frame_rate_N > 0 && InVideoFrame.frame_rate_D > 0 ? FTimespan::FromSeconds(0.5 * FrameRate.AsInterval()) : FTimespan::Zero();
		const int32 FirstField = InterlaceFieldOrder == EMediaIOInterlaceFieldOrder::TopFieldFirst ? 0 : 1;
		TSharedPtr<FNDIMediaTextureSample> FirstFieldSample;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			NDIlib_video_frame_v2_t Field;
			if (FNDIMediaTextureSample::ExtractField(InVideoFrame, Index == 0 ? FirstField : 1 - FirstField, InterleavedFieldBuffer, Field))
			{
				// Bob shows each field on its own: the second one is held back, or players that show the latest sample would
				// never show the first. It goes out at the first tick half a field after the frame arrived and after the first
				// one was shown, so that a player ticking at the field rate shows each field for one tick.
				const bool bDefer = Index == 1 && DeinterlaceMode == EDeinterlaceMode::Bob;
				const FTimespan FieldTime = OrderVideoSampleTime(SampleTime + FieldDuration * (Index - 0.5));
				TSharedPtr<FNDIMediaTextureSample> Sample = AddVideoFrame(Field, FieldTime, SourceTimecode, nullptr, bDefer ? ArrivalSeconds + 0.5 * FieldDuration.GetTotalSeconds() : 0.0);
				if (Index == 0)
				{
					FirstFieldSample = MoveTemp(Sample);
				}
			}
		}
		DeferredFirstField = DeferredField ? MoveTemp(FirstFieldSample) : nullptr;
		return;
	}

	AddVideoFrame(InVideoFrame, OrderVideoSampleTime(SampleTime), SourceTimecode, ReceivedFrame);
}

FTimespan FNDIMediaStreamPlayer::OrderVideoSampleTime(FTimespan InTime)
{
	// Only just after the last one, so that a backlog does not delay what follows it.
	if (FrameEvaluationType == EMediaIOSampleEvaluationType::Timecode)
	{
		return InTime;
	}
	if (LastVideoSampleTime != FTimespan::MinValue())
	{
		InTime = FMath::Max(InTime, LastVideoSampleTime + FTimespan(1));
	}
	LastVideoSampleTime = InTime;
	return InTime;
}

TSharedPtr<FNDIMediaTextureSample> FNDIMediaStreamPlayer::AddVideoFrame(const NDIlib_video_frame_v2_t& InVideoFrame, const FTimespan& InTime, const FTimecode& InTimecode, const TSharedPtr<FNDIReceivedVideoFrame>& InReceivedFrame, double InReleaseSeconds)
{
	// Burn Frame Timecode writes into the frame, which the other players sharing the receiver would see if it wasn't a copy.
	const bool bBurnIn = bEncodeTimecodeInTexel && InVideoFrame.frame_format_type == NDIlib_frame_format_type_progressive;

	TSharedRef<FNDIMediaTextureSample> TextureSample = TextureSamplePool->AcquireShared();
	if (TextureSample->Initialize(InVideoFrame, NdiColorSettings, InTime, InTimecode, bBurnIn ? nullptr : InReceivedFrame))
	{
		if (TextureSample->CustomConverter)
		{
			TextureSample->CustomConverter->Setup(TextureSample);
		}

		SetSampleColorConversion(*TextureSample);

		if (bBurnIn)
		{
			EMediaIOCoreEncodePixelFormat EncodePixelFormat;
			bool bEncodeSupported = true;

			if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_UYVY
				|| InVideoFrame.FourCC == NDIlib_FourCC_video_type_UYVA)
			{
				// Note: for UYVA, we can write in the UYVY part (even if it ends up being transparent).
				// todo: add support in FMediaIOCoreEncodeTime for single channel (R) format.
				EncodePixelFormat = EMediaIOCoreEncodePixelFormat::CharUYVY;
			}
			else if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_BGRA
				|| InVideoFrame.FourCC == NDIlib_FourCC_video_type_RGBA
				|| InVideoFrame.FourCC == NDIlib_FourCC_video_type_BGRX
				|| InVideoFrame.FourCC == NDIlib_FourCC_video_type_RGBX)
			{
				EncodePixelFormat = EMediaIOCoreEncodePixelFormat::CharBGRA;
			}
			else if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_P216
				|| InVideoFrame.FourCC == NDIlib_FourCC_video_type_PA16)
			{
				// Note: for PA16, we write in the P216 planes and leave the alpha plane as is.
				EncodePixelFormat = EMediaIOCoreEncodePixelFormat::YUVP216;
			}
			else
			{
				EncodePixelFormat = EMediaIOCoreEncodePixelFormat::CharUYVY;
				bEncodeSupported = false;
			}
			
			if (bEncodeSupported)
			{
				FMediaIOCoreEncodeTime EncodeTime(EncodePixelFormat, const_cast<void*>(TextureSample->GetBuffer()), InVideoFrame.line_stride_in_bytes, InVideoFrame.xres, InVideoFrame.yres);
				EncodeTime.Render(InTimecode.Hours, InTimecode.Minutes, InTimecode.Seconds, InTimecode.Frames);
			}
		}

		if (InReleaseSeconds > 0.0)
		{
			FScopeLock PendingFieldLock(&PendingFieldSyncContext);
			DeferredField = TextureSample;
			DeferredFieldReleaseSeconds = InReleaseSeconds;
			// Received in TickFetch, the first field is fetched in this tick. Received anywhere else, the next tick fetches it.
			bDeferredFieldTicked = IsInGameThread() && bFetchingInTickFetch;
			return TextureSample;
		}

		AddVideoSampleOrField(TextureSample, FFrameRate(InVideoFrame.frame_rate_N, InVideoFrame.frame_rate_D), InVideoFrame.timecode);
		return TextureSample;
	}
	return nullptr;
}

void FNDIMediaStreamPlayer::ReleaseDeferredField(bool bInNow)
{
	// Held while publishing, so that no newer sample can be published between taking the field and publishing it.
	FScopeLock PendingFieldLock(&PendingFieldSyncContext);
	if (!DeferredField)
	{
		return;
	}
	if (!bInNow)
	{
		// The first field stays the newest sample until it has been shown, or Latest evaluation would never show it. Just-In-Time
		// Rendering picks it on the render thread, at any time after the tick; otherwise the media texture fetches it in a tick.
		if (IsJustInTimeRenderingEnabled())
		{
			if (DeferredFirstField && !DeferredFirstField->bPickedToRender)
			{
				return;
			}
		}
		else if (!bDeferredFieldTicked)
		{
			bDeferredFieldTicked = true;
			return;
		}
		if (FPlatformTime::Seconds() < DeferredFieldReleaseSeconds)
		{
			return;
		}
	}
	DeferredFirstField.Reset();
	TSharedPtr<FNDIMediaTextureSample> Field = MoveTemp(DeferredField);
	AddVideoSample(Field.ToSharedRef());
}

void FNDIMediaStreamPlayer::AddVideoSampleOrField(const TSharedRef<FNDIMediaTextureSample>& InSample, const FFrameRate& InFrameRate, int64 InNdiTimecode)
{
	using EFieldLayout = FNDIMediaTextureSample::EFieldLayout;

	if (InSample->FieldLayout == EFieldLayout::Progressive)
	{
		// A first field left from interlaced input must not pair with a field that comes after progressive frames.
		{
			FScopeLock PendingFieldLock(&PendingFieldSyncContext);
			PendingFirstField.Reset();
		}
		AddVideoSample(InSample);
		return;
	}

	if (DeinterlaceMode == EDeinterlaceMode::Bob)
	{
		AddVideoSample(InSample);
		return;
	}

	const bool bIsFirstField = (InSample->FieldLayout == EFieldLayout::Field0) == (InterlaceFieldOrder == EMediaIOInterlaceFieldOrder::TopFieldFirst);
	if (DeinterlaceMode == EDeinterlaceMode::Discard)
	{
		if (bIsFirstField)
		{
			AddVideoSample(InSample);
		}
		return;
	}

	TSharedPtr<FNDIMediaTextureSample> FirstField;
	int64 FirstFieldNdiTimecode = 0;
	{
		FScopeLock PendingFieldLock(&PendingFieldSyncContext);
		if (bIsFirstField)
		{
			PendingFirstField = InSample;
			PendingFirstFieldNdiTimecode = InNdiTimecode;
			return;
		}
		FirstField = MoveTemp(PendingFirstField);
		FirstFieldNdiTimecode = PendingFirstFieldNdiTimecode;
	}

	// Without the first field, which was dropped, there is no frame to make.
	if (!FirstField)
	{
		return;
	}

	// The two fields of a frame are at most a field apart in the source's timecode (100 ns units); a larger gap means
	// the fields in between were dropped and these two belong to different frames.
	const int64 TimecodeGap = InNdiTimecode - FirstFieldNdiTimecode;
	const int64 FieldTicks = InFrameRate.Numerator > 0 && InFrameRate.Denominator > 0 ? static_cast<int64>(0.5 * InFrameRate.AsInterval() * ETimespan::TicksPerSecond) : 0;
	if (TimecodeGap < 0 || (FieldTicks > 0 && 2 * TimecodeGap > 3 * FieldTicks))
	{
		return;
	}

	TSharedRef<FNDIMediaTextureSample> FrameSample = TextureSamplePool->AcquireShared();
	if (FrameSample->InitializeFromFields(*FirstField, *InSample, DeinterlaceMode == EDeinterlaceMode::Blend, NdiColorSettings, InFrameRate))
	{
		if (FrameSample->CustomConverter)
		{
			FrameSample->CustomConverter->Setup(FrameSample);
		}

		SetSampleColorConversion(*FrameSample);
		AddVideoSample(FrameSample);
	}
}

void FNDIMediaStreamPlayer::HandleAudioFrameReceived(FNDIStreamReceiver* InReceiver, const NDIlib_audio_frame_v2_t& InAudioFrame, const FTimespan& /*InTime*/)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNDIMediaStreamPlayer::HandleAudioFrameReceived);
	SCOPE_CYCLE_COUNTER(STAT_NDIMedia_PlayerReceiveAudioFrame);

	if (!InReceiver)
	{
		return;
	}

	FNDIMediaRuntimeLibrary* NdiLib = InReceiver->GetNdiLib();
	if (!NdiLib || !NdiLib->IsLoaded())
	{
		return;
	}
	
	TSharedRef<FNDIMediaAudioSample> AudioSample = AudioSamplePool->AcquireShared();

	// UE wants 32bit signed interleaved audio data, so need to convert the NDI audio.
	// Fortunately the NDI library has a utility function to do that.

	// Get a buffer to convert to
	const int32 available_samples = InAudioFrame.no_samples * InAudioFrame.no_channels;
	void* SampleBuffer = AudioSample->RequestBuffer(available_samples);

	if (SampleBuffer != nullptr)
	{
		// Format to convert to
		NDIlib_audio_frame_interleaved_32s_t audio_frame_32s(
			InAudioFrame.sample_rate,
			InAudioFrame.no_channels,
			InAudioFrame.no_samples,
			InAudioFrame.timecode,
			20,
			static_cast<int32_t*>(SampleBuffer));

		// Convert received NDI audio
		NdiLib->Lib->util_audio_to_interleaved_32s_v2(&InAudioFrame, &audio_frame_32s);
		
		// Stamped like video and metadata: by the frame's timecode for timecode evaluation, on the player's clock otherwise.
		const FTimecode Timecode = InReceiver->ConvertTimecode(InAudioFrame.timecode);
		const FTimespan SampleTime = FrameEvaluationType == EMediaIOSampleEvaluationType::Timecode
			? Timecode.ToTimespan(InReceiver->GetCurrentFrameRate())
			: FTimespan::FromSeconds(GetPlatformSeconds());

		// Supply converted audio data
		if (AudioSample->SetProperties(available_samples
			, audio_frame_32s.no_channels
			, audio_frame_32s.sample_rate
			, SampleTime
			, Timecode))
		{
			NDIThreadAudioChannels = audio_frame_32s.no_channels;
			NDIThreadAudioSampleRate = audio_frame_32s.sample_rate;
			
			AddAudioSample(AudioSample);
		}
	}
}

void FNDIMediaStreamPlayer::HandleMetaDataReceived(FNDIStreamReceiver* InReceiver, FString InData, bool bInAttachedToVideoFrame)
{
	if (InReceiver == nullptr || bInAttachedToVideoFrame)
	{
		return;
	}

	ApplyNdiColorMetadata(InData);
}

void FNDIMediaStreamPlayer::HandleMetadataFrameReceived(FNDIStreamReceiver* InReceiver, const NDIlib_metadata_frame_t& InMetadataFrame, const FTimespan& /*InTime*/)
{
	// The receiver can be shared with a timecode provider, which fetches metadata whether or not this player captures it.
	if (InReceiver == nullptr || !bCaptureAncillary)
	{
		return;
	}

	const FFrameRate FrameRate = InReceiver->GetCurrentFrameRate();
	const FTimecode Timecode = InReceiver->ConvertTimecode(InMetadataFrame.timecode);
	const FTimespan SampleTime = FrameEvaluationType == EMediaIOSampleEvaluationType::Timecode ? Timecode.ToTimespan(FrameRate) : FTimespan::FromSeconds(GetPlatformSeconds());

	AddNdiMetadataSample(InMetadataFrame.p_data, SampleTime, Timecode, FrameRate);
}

void FNDIMediaStreamPlayer::AddNdiMetadataSample(const char* InData, const FTimespan& InTime, const FTimecode& InTimecode, const FFrameRate& InFrameRate)
{
	const TSharedRef<FMediaIOCoreBinarySampleBase> Sample = MetadataSamplePool->AcquireShared();

	// The terminator is not part of the payload.
	if (Sample->Initialize(reinterpret_cast<const uint8*>(InData), FCStringAnsi::Strlen(InData), InTime, InFrameRate, InTimecode))
	{
		AddMetadataSample(Sample);
	}
}

void FNDIMediaStreamPlayer::ApplyNdiColorMetadata(const FString& InData)
{
#if NDI_MEDIA_HDR_VALIDATION_TEST
	UE_LOGF(LogNDIMedia, VeryVerbose, "[HDR-TEST] Metadata packet received (Chars=%d, Has ndi_color_info=%ls)",
		InData.Len(),
		InData.Contains(TEXT("ndi_color_info"), ESearchCase::IgnoreCase) ? TEXT("Yes") : TEXT("No"));
#endif

	// Senders that attach the same metadata blob to every video frame would otherwise re-parse
	// XML each frame. Skip when the input hasn't changed since the last seen blob (cached below
	// regardless of parse outcome, so repeatedly-unparseable blobs are also skipped).
	{
		FScopeLock Lock(&MetadataColorSyncContext);
		if (LastAppliedMetadata.Equals(InData, ESearchCase::CaseSensitive))
		{
			return;
		}
		LastAppliedMetadata = InData;
	}

	const TOptional<UE::NDIMediaStreamPlayer::Private::FParsedNdiColorInfo> ParsedColorInfo = UE::NDIMediaStreamPlayer::Private::ParseNdiColorInfo(InData);
	if (!ParsedColorInfo.IsSet())
	{
#if NDI_MEDIA_HDR_VALIDATION_TEST
		if (InData.Contains(TEXT("ndi_color_info"), ESearchCase::IgnoreCase))
		{
			UE_LOGF(LogNDIMedia, Warning, "[HDR-TEST] Failed to parse ndi_color_info metadata. First 256 chars: %ls", *InData.Left(256));
		}
#endif
		return;
	}

	FScopeLock Lock(&MetadataColorSyncContext);
	if (ParsedColorInfo->Encoding.IsSet())
	{
		StreamEncodingOverride = ParsedColorInfo->Encoding.GetValue();
	}

	if (ParsedColorInfo->ColorSpace.IsSet())
	{
		StreamColorSpaceOverride = ParsedColorInfo->ColorSpace;
	}

#if NDI_MEDIA_HDR_VALIDATION_TEST
	UE_LOGF(LogNDIMedia, VeryVerbose, "[HDR-TEST] Stream overrides updated from metadata: Encoding=%ls ColorSpace=%ls",
		StreamEncodingOverride != UE::Color::EEncoding::None ? UE::NDIMediaStreamPlayer::Private::EncodingToString(StreamEncodingOverride) : TEXT("Unset"),
		StreamColorSpaceOverride.IsSet() ? *UE::NDIMediaStreamPlayer::Private::ColorSpaceToString(StreamColorSpaceOverride.GetValue()) : TEXT("Unset"));
#endif
}

void FNDIMediaStreamPlayer::ClearNdiColorMetadata()
{
	FScopeLock Lock(&MetadataColorSyncContext);
	StreamEncodingOverride = UE::Color::EEncoding::None;
	StreamColorSpaceOverride.Reset();
	LastAppliedMetadata.Reset();

#if NDI_MEDIA_HDR_VALIDATION_TEST
	UE_LOGF(LogNDIMedia, VeryVerbose, "[HDR-TEST] Cleared stream color metadata overrides.");
#endif
}

void FNDIMediaStreamPlayer::VerifyFrameDropCount()
{
	// todo
}

void FNDIMediaStreamPlayer::StartCaptureThread()
{
	StopCaptureThread();

	// Frame sync is meant to be asked for a frame each time one is shown.
	if (!Receiver || !CVarNDIUseCaptureThread.GetValueOnGameThread() || !FPlatformProcess::SupportsMultithreading() || Receiver->IsUsingFrameSync()
		|| (!bCaptureVideo && !bCaptureAudio && !bCaptureAncillary))
	{
		return;
	}

	CaptureStopEvent->Reset();

	// The thread is joined before the player closes, so it may use the player.
	CaptureThread = FThread(TEXT("NDIMediaCapture"), [this, CaptureReceiver = Receiver, bVideo = bCaptureVideo, bAudio = bCaptureAudio, bAncillary = bCaptureAncillary]()
	{
		// Bounded, so that a flood of audio or metadata can neither starve video nor keep the thread from stopping.
		constexpr int32 MaxFramesPerPass = 16;

		// The runtime's own wait would hold the receiver's lock, so with nothing received, it waits here before asking again.
		uint32 WaitMilliseconds = 0;
		while (!CaptureStopEvent->Wait(WaitMilliseconds))
		{
			const FTimespan Time = FTimespan::FromSeconds(FPlatformTime::Seconds());
			bool bReceived = false;

			if (bAudio)
			{
				for (int32 Count = 0; Count < MaxFramesPerPass && CaptureReceiver->FetchAudio(Time); ++Count)
				{
					bReceived = true;
				}
			}
			if (bVideo)
			{
				bReceived |= CaptureReceiver->FetchVideo(Time);
			}
			if (bAncillary)
			{
				for (int32 Count = 0; Count < MaxFramesPerPass && CaptureReceiver->FetchMetadata(Time); ++Count)
				{
					bReceived = true;
				}
			}

			WaitMilliseconds = bReceived ? 0 : 1;
		}
	});
}

void FNDIMediaStreamPlayer::StopCaptureThread()
{
	if (CaptureThread.IsJoinable())
	{
		CaptureStopEvent->Trigger();
		CaptureThread.Join();
	}
}

void FNDIMediaStreamPlayer::UpdateOCIOResources()
{
	TSharedPtr<FOpenColorIORenderPassResources> Resources;
	if (OCIOSettings && OCIOSettings->IsValid())
	{
		Resources = MakeShared<FOpenColorIORenderPassResources>(FOpenColorIORendering::GetRenderPassResources(*OCIOSettings, GMaxRHIFeatureLevel));
	}

	FScopeLock Lock(&OCIOResourcesSyncContext);
	OCIOResources = MoveTemp(Resources);
}

void FNDIMediaStreamPlayer::SetSampleColorConversion(FNDIMediaTextureSample& InSample)
{
	// The sample would otherwise cache them on the game thread later, after it may already have been rendered.
	if (IsInGameThread())
	{
		InSample.SetColorConversionSettings(OCIOSettings);
		return;
	}

	TSharedPtr<FOpenColorIORenderPassResources> Resources;
	{
		FScopeLock Lock(&OCIOResourcesSyncContext);
		Resources = OCIOResources;
	}
	InSample.SetColorConversionSettings(OCIOSettings, MoveTemp(Resources));
}

void FNDIMediaStreamPlayer::UpdateNdiColorSettings()
{
	// Samples keep the settings they were made with while the renderer reads them, so new settings go in a new object.
	const TSharedRef<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> Settings = MakeShared<FNativeMediaSourceColorSettings>();

	// First, we default to SDR as a fallback
	Settings->SetEncodingOverride(UE::Color::EEncoding::sRGB);
	Settings->SetColorSpaceOverride(UE::Color::FColorSpace::GetSRGB());
	Settings->SetReferenceWhiteOverride(UE::Color::EReferenceWhite::None);

#if NDI_MEDIA_HDR_VALIDATION_TEST
	const UE::Color::EEncoding PreSourceEncoding = Settings->GetEncodingOverride();
	const UE::Color::FColorSpace PreSourceColorSpace = Settings->GetColorSpaceOverride(UE::Color::FColorSpace::GetSRGB());
#endif

	// Next, we apply metadata read from the NDI stream
	{
		FScopeLock Lock(&MetadataColorSyncContext);

		if (StreamEncodingOverride != UE::Color::EEncoding::None)
		{
			Settings->SetEncodingOverride(StreamEncodingOverride);
		}

		if (StreamColorSpaceOverride.IsSet())
		{
			Settings->SetColorSpaceOverride(StreamColorSpaceOverride.GetValue());
		}
	}

	// Finally, we optionally apply user overrides
	if (SourceColorSettings)
	{
		// Copied under the settings' lock: the media source updates them on the game thread while frames arrive here.
		const FNativeMediaSourceColorSettings SourceSettings(*SourceColorSettings);
		if (SourceSettings.HasEncodingOverride())
		{
			Settings->SetEncodingOverride(SourceSettings.GetEncodingOverride());
			// Reference white is only meaningful paired with an explicit encoding override.
			Settings->SetReferenceWhiteOverride(SourceSettings.GetReferenceWhiteOverride());
		}
		if (SourceSettings.HasColorSpaceOverride())
		{
			Settings->SetColorSpaceOverride(SourceSettings.GetColorSpaceOverride(UE::Color::FColorSpace::GetSRGB()));
		}
	}

#if NDI_MEDIA_HDR_VALIDATION_TEST
	const bool bSourceHasEncodingOverride = SourceColorSettings ? SourceColorSettings->HasEncodingOverride() : false;
	const bool bSourceHasColorSpaceOverride = SourceColorSettings ? SourceColorSettings->HasColorSpaceOverride() : false;
	const UE::Color::EEncoding SourceEncoding =
		(bSourceHasEncodingOverride && SourceColorSettings)
			? SourceColorSettings->GetEncodingOverride()
			: UE::Color::EEncoding::None;
	const UE::Color::FColorSpace SourceColorSpace =
		(bSourceHasColorSpaceOverride && SourceColorSettings)
			? SourceColorSettings->GetColorSpaceOverride(UE::Color::FColorSpace::GetSRGB())
			: UE::Color::FColorSpace::GetSRGB();

	UE_LOGF(LogNDIMedia, VeryVerbose,
		"[HDR-TEST] PreSource NdiColorSettings: Encoding=%ls ColorSpace=%ls | MediaSource Overrides: HasEncoding=%ls(%ls) HasColorSpace=%ls(%ls)",
		UE::NDIMediaStreamPlayer::Private::EncodingToString(PreSourceEncoding),
		*UE::NDIMediaStreamPlayer::Private::ColorSpaceToString(PreSourceColorSpace),
		bSourceHasEncodingOverride ? TEXT("Yes") : TEXT("No"),
		bSourceHasEncodingOverride ? UE::NDIMediaStreamPlayer::Private::EncodingToString(SourceEncoding) : TEXT("N/A"),
		bSourceHasColorSpaceOverride ? TEXT("Yes") : TEXT("No"),
		bSourceHasColorSpaceOverride ? *UE::NDIMediaStreamPlayer::Private::ColorSpaceToString(SourceColorSpace) : TEXT("N/A"));

#endif

	NdiColorSettings = Settings;
}

bool FNDIMediaStreamPlayer::IsHardwareReady() const
{
	return NDIPlayerState == EMediaState::Playing;
}

void FNDIMediaStreamPlayer::SetupSampleChannels()
{
	FMediaIOSamplingSettings VideoSettings = BaseSettings;
	VideoSettings.BufferSize = MaxNumVideoFrameBuffer;
	Samples->InitializeVideoBuffer(VideoSettings);

	FMediaIOSamplingSettings AudioSettings = BaseSettings;
	AudioSettings.BufferSize = MaxNumAudioFrameBuffer;
	Samples->InitializeAudioBuffer(AudioSettings);

	FMediaIOSamplingSettings MetadataSettings = BaseSettings;
	MetadataSettings.BufferSize = MaxNumMetadataFrameBuffer;
	Samples->InitializeMetadataBuffer(MetadataSettings);
}

uint32 FNDIMediaStreamPlayer::GetNumVideoFrameBuffers() const
{
	return MaxNumVideoFrameBuffer;
}

TSharedPtr<FMediaIOCoreTextureSampleBase> FNDIMediaStreamPlayer::AcquireTextureSample_AnyThread() const
{
	// Needed by the deinterlacer and JITR.
	return TextureSamplePool->AcquireShared();
}

/**
 * Implementation of a sample converter that is used in the JITR code path.
 * It behaves like the base class if the samples don't have a custom converter.
 * When NDI samples have a custom converter, this wrapping converter will
 * call it on the Proxy sample to render in the provided destination render target.
 * In that case, the converter is not a "preprocess only" but rather just a "default" converter.
 */
class FNDIMediaTextureSampleConverterWrapper : public FMediaIOCoreTextureSampleConverter
{
public:
	//~ Begin IMediaTextureSampleConverter
	virtual bool Convert(FRHICommandListImmediate& RHICmdList, FTextureRHIRef& InDstTexture, const FConversionHints& Hints) override
	{
		// Base class will set up the proxy sample with the selected sample according to JITR logic.
		if (!FMediaIOCoreTextureSampleConverter::Convert(RHICmdList, InDstTexture, Hints))
		{
			return false;
		}

		TSharedPtr<FMediaIOCoreTextureSampleBase> ProxySample = JITRProxySample.Pin();
		if (!ProxySample.IsValid())
		{
			return false;
		}

		// We should then be able to actually convert the sample to the destination using the NDI custom converter from the sample.
		const FNDIMediaTextureSample* ProxySampleNdi = static_cast<FNDIMediaTextureSample*>(ProxySample.Get());

		if (ProxySampleNdi->bIsCustomFormat)
		{
			if (IMediaTextureSampleConverter* CustomConverter = ProxySampleNdi->CustomConverter.Get())
			{
				// This can be null if the stream switches format on the fly and we have stale samples with a custom format (ignore them).
				if (InDstTexture.IsValid())
				{
					return CustomConverter->Convert(RHICmdList, InDstTexture, Hints);
				}
			}
			return false;
		}

		// if it is not a custom format, continue the conversion through media texture pipeline instead.
		return true;
	}

	virtual uint32 GetConverterInfoFlags() const override
	{
		// We need to check in the player if the sample to render has a custom converter, if so
		// we need to indicate that the converter will do a full conversion by returning the default flags.
		if (TSharedPtr<FMediaIOCoreTextureSampleBase> ProxySample = JITRProxySample.Pin())
		{
			if (TSharedPtr<FMediaIOCorePlayerBase> Player = ProxySample->GetPlayer())
			{
				if (static_cast<FNDIMediaStreamPlayer*>(Player.Get())->PickedSampleHasCustomConverter_RenderThread(*ProxySample))
				{
					// Behave like a default converter (that will actually do the conversion).
					return ConverterInfoFlags_Default;
				}
			}
		}

		return FMediaIOCoreTextureSampleConverter::GetConverterInfoFlags();
	}
	//~ End IMediaTextureSampleConverter
};

TSharedPtr<FMediaIOCoreTextureSampleConverter> FNDIMediaStreamPlayer::CreateTextureSampleConverter() const
{
	return MakeShared<FNDIMediaTextureSampleConverterWrapper>();
}

#if WITH_EDITOR
void FNDIMediaStreamPlayer::GetAnalyticsEventAttributes(const FString& EventName,TArray<FAnalyticsEventAttribute>& InOutAttributes) const
{
	if (!Receiver.IsValid())
	{
		return;
	}

	const FIntPoint& Resolution = Receiver->GetCurrentResolution();
	InOutAttributes.Add(FAnalyticsEventAttribute(TEXT("ResolutionWidth"), FString::Printf(TEXT("%d"), Resolution.X)));
	InOutAttributes.Add(FAnalyticsEventAttribute(TEXT("ResolutionHeight"), FString::Printf(TEXT("%d"), Resolution.Y)));
	InOutAttributes.Add(FAnalyticsEventAttribute(TEXT("FrameRate"), Receiver->GetCurrentFrameRate().ToPrettyText().ToString()));

	// The frame handlers can update these on the capture thread.
	TOptional<UE::Color::FColorSpace> ColorSpaceOverride;
	UE::Color::EEncoding EncodingOverride = UE::Color::EEncoding::None;
	{
		FScopeLock Lock(&MetadataColorSyncContext);
		ColorSpaceOverride = StreamColorSpaceOverride;
		EncodingOverride = StreamEncodingOverride;
	}

	if (ColorSpaceOverride.IsSet())
	{
		const UE::Color::FColorSpace& ColorSpace = ColorSpaceOverride.GetValue();
		FVector2d Red, Green, Blue, White;
		ColorSpace.GetChromaticities(Red, Green, Blue, White);
		const FString ColorSpaceStr = FString::Format(TEXT("R:{0} G:{1} B:{2} W:{3}"), { Red.ToString(), Green.ToString(), Blue.ToString(), White.ToString() });
		InOutAttributes.Add(FAnalyticsEventAttribute(TEXT("ColorSpaceOverride"), ColorSpaceStr));
	}

	if (EncodingOverride != UE::Color::EEncoding::None)
	{
		InOutAttributes.Add(FAnalyticsEventAttribute(TEXT("Encoding"), UEnum::GetValueAsString((ETextureSourceEncoding)EncodingOverride)));
	}

	InOutAttributes.Add(FAnalyticsEventAttribute(TEXT("UsesOCIO"), OCIOSettings.IsValid() && OCIOSettings->IsValid() ? TEXT("Yes") : TEXT("No")));
}
#endif

//~ ITimedDataInput interface
void FNDIMediaStreamPlayer::SetEvaluationType(ETimedDataInputEvaluationType InEvaluation)
{
	Super::SetEvaluationType(InEvaluation);
	FrameEvaluationType = EvaluationType;
}

#if WITH_EDITOR
const FSlateBrush* FNDIMediaStreamPlayer::GetDisplayIcon() const
{
	return nullptr;
}
#endif


#undef LOCTEXT_NAMESPACE
