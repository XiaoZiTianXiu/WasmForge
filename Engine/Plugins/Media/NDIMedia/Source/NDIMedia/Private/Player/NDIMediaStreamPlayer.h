// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "HAL/Thread.h"
#include "MediaIOCoreDefinitions.h"
#include "MediaIOCorePlayerBase.h"
#include "NDIMediaAPI.h"
#include "UObject/ObjectKey.h"
#include "ColorManagement/ColorSpace.h"

#include <atomic>

class FNDIMediaAudioSamplePool;
class FNDIMediaBinarySamplePool;
class FNDIMediaRuntimeLibrary;
class FNDIMediaTextureSample;
class FNDIMediaTextureSamplePool;
class FNDIReceivedVideoFrame;
class FNDIStreamReceiver;

/**
 * Implementation of the Media player for an NDI stream.
 */
class FNDIMediaStreamPlayer : public FMediaIOCorePlayerBase
{
	using Super = FMediaIOCorePlayerBase;

public:
	FNDIMediaStreamPlayer(IMediaEventSink& InEventSink);

	virtual ~FNDIMediaStreamPlayer() override;

	//~ Begin IMediaPlayer
	virtual FGuid GetPlayerPluginGUID() const override;
	virtual bool Open(const FString& InUrl, const IMediaOptions* InOptions) override;
	virtual void Close() override;
	virtual FString GetStats() const override;
	virtual void TickInput(FTimespan InDeltaTime, FTimespan InTime) override;
	virtual void TickFetch(FTimespan InDeltaTime, FTimespan InTime) override;
	//~ End IMediaPlayer

	/**
	 * Whether the sample that Just-In-Time Rendering renders for InProxySample in this render thread frame has a custom
	 * converter. Picks that sample now, and the frame renders it, and gives InProxySample its configuration, so that the
	 * conversion and its output texture match it. Render thread only.
	 */
	bool PickedSampleHasCustomConverter_RenderThread(FMediaIOCoreTextureSampleBase& InProxySample);

	/** Returns the receiver this player is using, or null while closed. Game thread only. */
	TSharedPtr<FNDIStreamReceiver> GetReceiver() const
	{
		return Receiver;
	}

protected:
	//~ Begin FMediaIOCorePlayerBase
	virtual bool IsHardwareReady() const override;
	virtual void SetupSampleChannels() override;
	virtual uint32 GetNumVideoFrameBuffers() const override;
	virtual TSharedPtr<FMediaIOCoreTextureSampleBase> AcquireTextureSample_AnyThread() const override;
	virtual TSharedPtr<FMediaIOCoreTextureSampleConverter> CreateTextureSampleConverter() const override;
	virtual TSharedPtr<FMediaIOCoreTextureSampleBase> PickSampleToRender_RenderThread(const FFrameInfo& InFrameInformation) override;

#if WITH_EDITOR
	virtual FString GetAnalyticsEventPrefix() const override { return TEXT("MediaFramework.NDI"); }
	virtual void GetAnalyticsEventAttributes(const FString& EventName, TArray<FAnalyticsEventAttribute>& InOutAttributes) const override;
	virtual bool ShouldAutoRecordSourceOpenedEvent() const override { return false; }
#endif
	//~ End FMediaIOCorePlayerBase

public:
	//~ Begin ITimedDataInput
	virtual void SetEvaluationType(ETimedDataInputEvaluationType InEvaluation) override;
#if WITH_EDITOR
	virtual const FSlateBrush* GetDisplayIcon() const override;
#endif
	//~ End ITimedDataInput

private:
#if WITH_EDITOR
	void OnOptionsChanged(UObject* InOptions, FPropertyChangedEvent& InPropertyChanged);
#endif

	/** Callback handler for video frame reception. */
	void HandleVideoFrameReceived(FNDIStreamReceiver* InReceiver, const NDIlib_video_frame_v2_t& InVideoFrame, const FTimespan& InTime, const TSharedPtr<FNDIReceivedVideoFrame>& InReceivedFrame);

	/** Callback handler for audio frame reception. */
	void HandleAudioFrameReceived(FNDIStreamReceiver* InReceiver, const NDIlib_audio_frame_v2_t& InAudioFrame, const FTimespan& InTime);

	/** Callback handler for metadata reception. */
	void HandleMetaDataReceived(FNDIStreamReceiver* InReceiver, FString InData, bool bInAttachedToVideoFrame);

	/** Callback handler for metadata frames, which are not attached to a video frame. */
	void HandleMetadataFrameReceived(FNDIStreamReceiver* InReceiver, const NDIlib_metadata_frame_t& InMetadataFrame, const FTimespan& InTime);

	/** Publishes NDI metadata, a UTF-8 XML string, as a metadata sample. */
	void AddNdiMetadataSample(const char* InData, const FTimespan& InTime, const FTimecode& InTimecode, const FFrameRate& InFrameRate);

	/**
	 * Makes a sample of a progressive frame or a field, and queues it now or, if InReleaseSeconds is set, holds it back as
	 * DeferredField. If InReceivedFrame is set, the sample shows its buffers instead of a copy. Returns the sample, or null
	 * if the frame could not be made.
	 */
	TSharedPtr<FNDIMediaTextureSample> AddVideoFrame(const NDIlib_video_frame_v2_t& InVideoFrame, const FTimespan& InTime, const FTimecode& InTimecode, const TSharedPtr<FNDIReceivedVideoFrame>& InReceivedFrame, double InReleaseSeconds = 0.0);

	/** Queues the held back field now, or once its time has come and the first field has been shown. Called by TickFetch if not now. */
	void ReleaseDeferredField(bool bInNow);

	/**
	 * Returns InTime, or just after the last video sample's time if that is later, with platform time evaluation. Samples
	 * are picked on the order of their times, which frames fetched closer together than they were sent would break, as
	 * the second field of an interleaved frame is stamped after its arrival.
	 */
	FTimespan OrderVideoSampleTime(FTimespan InTime);

	/**
	 * Queues a frame, or what the deinterlace mode makes of a field: itself, nothing, or a frame made with the other field.
	 * InNdiTimecode is the source's timecode of the frame, which tells whether two fields belong to the same frame.
	 */
	void AddVideoSampleOrField(const TSharedRef<FNDIMediaTextureSample>& InSample, const FFrameRate& InFrameRate, int64 InNdiTimecode);

	void VerifyFrameDropCount();

	/** Receives from Receiver on CaptureThread instead of in TickFetch, if enabled. Game thread only. */
	void StartCaptureThread();

	/** Stops receiving on CaptureThread and waits for the frame it is handling. Game thread only. */
	void StopCaptureThread();

	/** Caches the OCIO render resources of OCIOSettings, which samples made on other threads take. Game thread only. */
	void UpdateOCIOResources();

	/** Gives InSample the OCIO settings, with render resources cached on the game thread if made on another thread. */
	void SetSampleColorConversion(FNDIMediaTextureSample& InSample);

	/** Update the color settings resulting from Ndi setting + media source overrides. */
	void UpdateNdiColorSettings();

	/** Parse and apply stream color metadata received from NDI. */
	void ApplyNdiColorMetadata(const FString& InData);

	/** Clear stream-derived color metadata. */
	void ClearNdiColorMetadata();

private:
	/** Keep track of the options (media source) object this player was opened with to filter global events. */
	FObjectKey OptionsObject;

	/** Indicate if currently in a reopening sequence. */
	bool bIsReopening = false;

#if WITH_EDITOR
	/** One-shot guard so the source-opened analytics event fires at most once per open. */
	bool bHasRecordedSourceOpenedEvent = false;
#endif

	/** Maximum Audio Sample Pool size */
	int32 MaxNumAudioFrameBuffer = 0;
	
	/** Maximum Metadata Sample Pool size */
	int32 MaxNumMetadataFrameBuffer = 0;

	/** Maximum Video Sample Pool size */
	int32 MaxNumVideoFrameBuffer = 0;

	/** Determines which of the sample streams to capture (mirrors MediaSource). */
	bool bCaptureVideo = true;
	bool bCaptureAudio = false;
	bool bCaptureAncillary = false;

	/** Whether to use the time code embedded in video frames. */
	bool bEncodeTimecodeInTexel = false;

	/**
	 * How fields are shown, from the media source's Deinterlacer. The NDI runtime delivers each field on its own,
	 * so the deinterlacers' behavior is reproduced on fields instead of running them, as they split whole frames.
	 */
	enum class EDeinterlaceMode : uint8
	{
		/** Every field, at the frame's height. */
		Bob,
		/** The two fields of each frame woven, then filtered vertically so that moving parts show no combing. */
		Blend,
		/** Only the first field of each frame, at the frame's height. */
		Discard,
		/** The two fields of each frame woven back into it. Used when there is no deinterlacer. */
		Weave
	};
	EDeinterlaceMode DeinterlaceMode = EDeinterlaceMode::Bob;

	/** Which field of a frame comes first: field 0 for top field first. */
	EMediaIOInterlaceFieldOrder InterlaceFieldOrder = EMediaIOInterlaceFieldOrder::TopFieldFirst;

	/** The first field of the frame being made, for Blend and Weave, and its source timecode. */
	TSharedPtr<FNDIMediaTextureSample> PendingFirstField;
	int64 PendingFirstFieldNdiTimecode = 0;

	/**
	 * The second field of an interleaved frame shown by Bob, held back until FPlatformTime::Seconds() reaches
	 * DeferredFieldReleaseSeconds and the first field, DeferredFirstField, has been shown: picked by Just-In-Time Rendering,
	 * or without it, fetched in a tick, which bDeferredFieldTicked tells.
	 */
	TSharedPtr<FNDIMediaTextureSample> DeferredField;
	TSharedPtr<FNDIMediaTextureSample> DeferredFirstField;
	double DeferredFieldReleaseSeconds = 0.0;
	bool bDeferredFieldTicked = false;

	/** Whether TickFetch is receiving frames itself. Game thread only. */
	bool bFetchingInTickFetch = false;

	/**
	 * Protects PendingFirstField and DeferredField, and orders sample publication, as video frames may be received on
	 * another thread than the one ticking or closing the player. Recursive.
	 */
	FCriticalSection PendingFieldSyncContext;

	/** Time of the last video sample made, with platform time evaluation. */
	FTimespan LastVideoSampleTime = FTimespan::MinValue();

	/** Fields extracted from interleaved frames, reused between frames. */
	TArray<uint8> InterleavedFieldBuffer;

	/** EvaluationType, for the frame handlers, which can run on the capture thread while the game thread changes it. */
	std::atomic<EMediaIOSampleEvaluationType> FrameEvaluationType = EMediaIOSampleEvaluationType::PlatformTime;

	/** Size of the frames the player outputs, from the last video frame received: twice the height of a field. */
	std::atomic<FIntPoint> ReceivedFrameDim = FIntPoint::ZeroValue;

	/** The sample picked for Just-In-Time Rendering in render thread frame PickedSampleFrame, for the proxy sample at PickedSampleProxy (compared, never dereferenced). Render thread only. */
	TSharedPtr<FMediaIOCoreTextureSampleBase> PickedSample;
	uint64 PickedSampleFrame = TNumericLimits<uint64>::Max();
	const void* PickedSampleProxy = nullptr;

	/** Used to flag which sample types we advertise as supported for timed data monitoring */
	EMediaIOSampleType SupportedSampleTypes = EMediaIOSampleType::None;

	/** Current state of the media player. */
	EMediaState NDIPlayerState = EMediaState::Closed;

	/** Number of channels from the last audio frame received. */
	std::atomic<uint32> NDIThreadAudioChannels = 0;

	/** Sample rate from the last audio frame received. */
	std::atomic<uint32> NDIThreadAudioSampleRate = 0;

	/** Container for local stream color settings. */
	TSharedPtr<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> NdiColorSettings;
	
	/** The media event sink. */
	IMediaEventSink& EventSink;

	/** Current stream receiver */
	TSharedPtr<FNDIStreamReceiver> Receiver;

	/** Receives video, audio and metadata from Receiver while the player is open, unless the game thread does. */
	FThread CaptureThread;

	/** Triggered to stop CaptureThread. */
	FEventRef CaptureStopEvent{EEventMode::ManualReset};

	/** The render resources of OCIOSettings, cached on the game thread, and its lock. */
	TSharedPtr<struct FOpenColorIORenderPassResources> OCIOResources;
	FCriticalSection OCIOResourcesSyncContext;

	/** Handles for the receiver delegates */ 
	FDelegateHandle VideoReceivedHandle;
	FDelegateHandle AudioReceivedHandle;
	FDelegateHandle MetadataReceivedHandle;
	FDelegateHandle MetadataFrameReceivedHandle;
	FDelegateHandle ConnectedHandle;
	FDelegateHandle DisconnectedHandle;

	/** Protects stream color metadata values when metadata is received from another thread. */
	mutable FCriticalSection MetadataColorSyncContext;

	/** Latest stream-derived color metadata interpreted from NDI metadata packets. */
	UE::Color::EEncoding StreamEncodingOverride = UE::Color::EEncoding::None;
	TOptional<UE::Color::FColorSpace> StreamColorSpaceOverride;

	/** Last metadata blob fed to ApplyNdiColorMetadata; used to skip re-parsing identical frame-attached metadata. */
	FString LastAppliedMetadata;

	/** Media Sample pools */
	TUniquePtr<FNDIMediaTextureSamplePool> TextureSamplePool;
	TUniquePtr<FNDIMediaAudioSamplePool> AudioSamplePool;
	TUniquePtr<FNDIMediaBinarySamplePool> MetadataSamplePool;
};
