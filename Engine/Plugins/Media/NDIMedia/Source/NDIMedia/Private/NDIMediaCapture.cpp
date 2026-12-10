// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaCapture.h"

#include "Containers/StringConv.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "MediaIOCoreSubsystem.h"
#include "MediaTexture.h"
#include "Misc/ScopeTryLock.h"
#include "NDIMediaAPI.h"
#include "NDIMediaLog.h"
#include "NDIMediaModule.h"
#include "NDIMediaOutput.h"
#include "NDIMediaSubsystem.h"
#include "NDITimecode.h"
#include "Slate/SceneViewport.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::NDIMediaCapture::Private
{
	/** Most metadata frames waiting to be sent; more are refused, so a capture that sends no video cannot pile them up. */
	constexpr int32 MaxPendingMetadata = 64;

	/** Most metadata frames taken from the receivers in one exchange, so receivers cannot hold the capture lock. */
	constexpr int32 MaxReceivedPerExchange = 64;

	/** The frame metadata to send with one captured frame, as the NUL-terminated UTF-8 NDI takes. */
	class FFrameUserData : public FMediaCaptureUserData
	{
	public:
		TArray<ANSICHAR> Metadata;
	};
}

class UNDIMediaCapture::FNDICaptureInstance
{
public:
	FNDICaptureInstance(const TSharedPtr<FNDIMediaRuntimeLibrary>& InNDILib, const UNDIMediaOutput& InMediaOutput)
		: NDILibHandle(InNDILib)
		, NDILib(InNDILib ? InNDILib->Lib : nullptr)
	{
		FullSenderName = InMediaOutput.GroupName.IsEmpty() ? InMediaOutput.SourceName
			: FString::Printf(TEXT("%s_%s"), *InMediaOutput.GroupName, *InMediaOutput.SourceName);
		
		if (NDILib != nullptr)
		{
			NDIlib_send_create_t SendDesc{};
			
			FTCHARToUTF8 InNDIName(*InMediaOutput.SourceName);
			FTCHARToUTF8 InGroup(*InMediaOutput.GroupName);
			
			SendDesc.p_ndi_name = InNDIName.Get();
			SendDesc.p_groups = (!InMediaOutput.GroupName.IsEmpty()) ? InGroup.Get() : nullptr;

			// Don't clock audio, normally, if audio and video is
			SendDesc.clock_audio = false;

			// Clocked video
			SendDesc.clock_video = true;

			Sender = NDILib->send_create(&SendDesc);

			if (Sender)
			{
				NDILibHandle->Senders.Add(FullSenderName);
			}
			else
			{
				// Likely cause of failure is having source name collision.
				if (NDILibHandle->Senders.Contains(FullSenderName))
				{
					UE_LOGF(LogNDIMedia, Error, "Failed to create NDI capture \"%ls\". A source of the same name has already been created.", *FullSenderName);
				}
				else
				{
					UE_LOGF(LogNDIMedia, Error, "Failed to create NDI capture \"%ls\".", *FullSenderName);	
				}
			}
		}

		// Keep track of specified frame rate.
		FrameRate = InMediaOutput.FrameRate;
		OutputType = InMediaOutput.OutputType;

		// Caution: logic inversion, on purpose, because for this class, async 
		// enables more work, while sync disables, and I prefer having my inverted
		// logic in one place, here instead of all over the place in this class.
		// bWaitForSyncEvent logic in Media Output is inverted to match with BlackMedia
		// and AJA Media Output's properties, in the hope that it makes it easier to
		// generically manage those objects.
		bAsyncSend = !InMediaOutput.bWaitForSyncEvent;

		if (bAsyncSend)
		{
			// Prepare our video frame buffers for async send.

			// Documentation and samples indicate only 2 buffers should be 
			// necessary. But, considering potential difference in frame rates,
			// ranging from 30 to 240, better be safe. We could even expose 
			// this in case issues pop up.
			static constexpr int32 NumVideoFrameBuffers = 3;	// Experimental.

			VideoFrameBuffers.SetNum(NumVideoFrameBuffers);
		}

		// Prepare the audio frame circular buffer.
		static constexpr int32 NumAudioFrameBuffers = 2;
		AudioFrameBuffers.SetNum(NumAudioFrameBuffers);
	}

	~FNDICaptureInstance()
	{
		if (Sender)
		{
			if (NDILibHandle)
			{
				NDILibHandle->Senders.Remove(FullSenderName);
			}
			
			if (NDILib)
			{
				// Force sync in case some data is still used by the ndi encoder.
				NDILib->send_send_video_v2(Sender, nullptr);

				// Destroy the NDI sender
				NDILib->send_destroy(Sender);
			}

			Sender = nullptr;
		}
	}

	struct FVideoFrameBuffer
	{
		int32 Height;
		int32 BytesPerRow;
		TArray<uint8> Data;

		/** The user data holding the frame metadata sent with Data, which must also stay valid until the next send. */
		TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> UserData;

		FVideoFrameBuffer(int32 InHeight, int32 InBytesPerRow)
			: Height(InHeight)
			, BytesPerRow(InBytesPerRow)
		{
			Data.SetNumUninitialized(InHeight * InBytesPerRow, EAllowShrinking::Yes);
		}

		FVideoFrameBuffer* EnsureSize(int32 InHeight, int32 InBytesPerRow)
		{
			if (Height != InHeight || BytesPerRow != InBytesPerRow)
			{
				Height = InHeight;
				BytesPerRow = InBytesPerRow;
				Data.SetNumUninitialized(InHeight * InBytesPerRow, EAllowShrinking::Yes);
			}
			return this;
		}

		uint8* GetData()
		{
			return Data.GetData();
		}

	};

	FVideoFrameBuffer* GetNextVideoFrameBuffer(int InHeight, int InBytesPerRow)
	{
		// Move to next video frame buffer in the circular array.
		VideoFrameBufferCurrentIndex++;
		if (VideoFrameBufferCurrentIndex >= VideoFrameBuffers.Num())
		{
			VideoFrameBufferCurrentIndex = 0;
		}

		// Lazy allocation
		if (!VideoFrameBuffers[VideoFrameBufferCurrentIndex].IsValid())
		{
			VideoFrameBuffers[VideoFrameBufferCurrentIndex] = MakeUnique<FVideoFrameBuffer>(InHeight, InBytesPerRow);
		}

		// Ensure video frame buffer is of proper size.
		return VideoFrameBuffers[VideoFrameBufferCurrentIndex]->EnsureSize(InHeight, InBytesPerRow);
	}
	
	bool UpdateAudioOutput(const FAudioDeviceHandle& InAudioDeviceHandle, const UNDIMediaOutput& InMediaOutput)
	{
		bSendAudioOnlyIfReceiversConnected = InMediaOutput.bSendAudioOnlyIfReceiversConnected;

		if (GEngine && InMediaOutput.bOutputAudio)
		{
			UMediaIOCoreSubsystem::FCreateAudioOutputArgs Args;
			Args.NumOutputChannels = static_cast<int32>(InMediaOutput.NumOutputAudioChannels);
			Args.TargetFrameRate = InMediaOutput.FrameRate;
			Args.MaxSampleLatency = Align(InMediaOutput.AudioBufferSize, 4);
			Args.OutputSampleRate = static_cast<uint32>(InMediaOutput.AudioSampleRate);
			Args.AudioDeviceHandle = InAudioDeviceHandle;
			AudioOutput = GEngine->GetEngineSubsystem<UMediaIOCoreSubsystem>()->CreateAudioOutput(Args);
			return AudioOutput.IsValid();
		}
		
		AudioOutput.Reset();
		return false;
	}

	struct FAudioFrameBuffer
	{
		TArray<float> Data;

		FAudioFrameBuffer(int32 InNumSamples)
		{
			Data.Reset(InNumSamples);
		}

		float* Reset(int32 InNumSamples)
		{
			Data.Reset(InNumSamples);
			return Data.GetData();
		}
	};
	
	float* GetNextAudioFrameBuffer(int32 InNumSamples)
	{
		// Move to next audio frame buffer in the circular array.
		AudioFrameBufferCurrentIndex++;
		if (AudioFrameBufferCurrentIndex >= AudioFrameBuffers.Num())
		{
			AudioFrameBufferCurrentIndex = 0;
		}

		// Lazy allocation
		if (!AudioFrameBuffers[AudioFrameBufferCurrentIndex].IsValid())
		{
			AudioFrameBuffers[AudioFrameBufferCurrentIndex] = MakeUnique<FAudioFrameBuffer>(InNumSamples);
		}

		// Ensure audio frame buffer is of proper size.
		return AudioFrameBuffers[AudioFrameBufferCurrentIndex]->Reset(InNumSamples);
	}
	
	void OutputAudio(int64 InTimeCode)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UNDIMediaCapture::OutputAudio);

		// Take a local copy of the audio output in case it is switched from the main thread.
		const TSharedPtr<FMediaIOAudioOutput> LocalAudioOutput = AudioOutput;
		if (!LocalAudioOutput)
		{
			return;
		}

		// This returns an interleaved buffer with NumOutputChannels.
		TArray<float> InterleavedAudioBuffer = LocalAudioOutput->GetAllAudioSamples<float>();
		
		if (!Sender || (bSendAudioOnlyIfReceiversConnected && NDILib->send_get_no_connections(Sender, 0) <= 0))
		{
			return;
		}
		
		// Convert from the interleaved audio that Unreal Engine produces
		const int32 NumChannels = LocalAudioOutput->NumOutputChannels;
		const int32 NumSamples = InterleavedAudioBuffer.Num();
		const int32 NumSamplesPerChannel = InterleavedAudioBuffer.Num() / NumChannels;

		NDIlib_audio_frame_interleaved_32f_t NDI_interleaved_audio_frame;
		NDI_interleaved_audio_frame.timecode = InTimeCode;
		NDI_interleaved_audio_frame.sample_rate = LocalAudioOutput->OutputSampleRate;
		NDI_interleaved_audio_frame.no_channels = NumChannels;	
		NDI_interleaved_audio_frame.no_samples = NumSamplesPerChannel;
		NDI_interleaved_audio_frame.p_data = InterleavedAudioBuffer.GetData();
	
		NDIlib_audio_frame_v2_t NDI_audio_frame;
		NDI_audio_frame.p_data = GetNextAudioFrameBuffer(NumSamples);
		NDI_audio_frame.channel_stride_in_bytes = (NumSamplesPerChannel) * sizeof(float);

		NDILib->util_audio_from_interleaved_32f_v2(&NDI_interleaved_audio_frame, &NDI_audio_frame);
		NDILib->send_send_audio_v2(Sender, &NDI_audio_frame);
	}

	/**
	 * Sends a captured frame, with the frame metadata of InUserData if any, then exchanges metadata. Called on the
	 * capture thread with the capture's CaptureInstanceCriticalSection held.
	 */
	void SendVideoFrame(const FCaptureBaseData& InBaseData, const TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe>& InUserData, void* InBuffer, int32 Width, int32 Height, int32 BytesPerRow)
	{
		if (!Sender)
		{
			return;
		}

		NDIlib_video_frame_v2_t NDI_video_frame;

		// The logic for now is that if we have a Fill and Key, the format is RGBA because we don't support
		// the conversion to the semi planar format YUVA for now.
		const bool bIsRGBA = OutputType == EMediaIOOutputType::FillAndKey ? true : false;

		// HACK fix bug until media capture is fixed.
		if (BytesPerRow == 0)
		{
			BytesPerRow = Width * 4;
		}

		// Note: for YUV format (422), width has been divided by 2.
		NDI_video_frame.xres = bIsRGBA ? Width : Width * 2;
		NDI_video_frame.yres = Height;
		NDI_video_frame.FourCC = bIsRGBA ? NDIlib_FourCC_type_BGRA : NDIlib_FourCC_type_UYVY;
		NDI_video_frame.p_data = static_cast<uint8_t*>(InBuffer);
		NDI_video_frame.line_stride_in_bytes = BytesPerRow;
		NDI_video_frame.frame_rate_D = FrameRate.Denominator;
		NDI_video_frame.frame_rate_N = FrameRate.Numerator;
		NDI_video_frame.timecode = UE::NDIMedia::ToNDITimecode(InBaseData.SourceFrameTimecode, InBaseData.SourceFrameTimecodeFramerate);

		OutputAudio(NDI_video_frame.timecode);

		// GetCaptureFrameUserData_GameThread is the only source of this capture's user data.
		const UE::NDIMediaCapture::Private::FFrameUserData* FrameUserData = static_cast<const UE::NDIMediaCapture::Private::FFrameUserData*>(InUserData.Get());

		if (bAsyncSend)
		{
			// For async send, the memory buffer needs to remain valid until the next call.
			// 
			// Since the incoming buffer (InBuffer) is a mapped memory region from a texture that gets unmapped
			// right after this call returns, we need to make a copy.
			//
			FVideoFrameBuffer* VideoFrameBuffer = GetNextVideoFrameBuffer(Height, BytesPerRow);
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(UNDIMediaCapture::CopyVideoFrameBuffer);
				FMemory::Memcpy(VideoFrameBuffer->GetData(), InBuffer, Height * BytesPerRow);
			}
			VideoFrameBuffer->UserData = InUserData;
			NDI_video_frame.p_metadata = FrameUserData ? FrameUserData->Metadata.GetData() : nullptr;
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(NDIlib_send_send_video_async_v2);
				NDI_video_frame.p_data = VideoFrameBuffer->GetData();
				NDILib->send_send_video_async_v2(Sender, &NDI_video_frame);
			}
		}
		else
		{
			// send the video synchroneously.
			TRACE_CPUPROFILER_EVENT_SCOPE(NDIlib_send_send_video_v2);
			NDI_video_frame.p_data = static_cast<uint8_t*>(InBuffer);
			NDI_video_frame.p_metadata = FrameUserData ? FrameUserData->Metadata.GetData() : nullptr;
			NDILib->send_send_video_v2(Sender, &NDI_video_frame);
		}

		ExchangeMetadata();
	}

	/**
	 * Returns the user data carrying InFrameMetadata, or null if there is none. Frames share the converted metadata until
	 * it changes; it is never modified once made. Game thread.
	 */
	TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> GetFrameUserData(const FString* InFrameMetadata)
	{
		if (!InFrameMetadata)
		{
			return nullptr;
		}

		if (!CachedFrameUserData.IsValid() || !CachedFrameMetadata.Equals(*InFrameMetadata, ESearchCase::CaseSensitive))
		{
			const TSharedRef<UE::NDIMediaCapture::Private::FFrameUserData, ESPMode::ThreadSafe> UserData = MakeShared<UE::NDIMediaCapture::Private::FFrameUserData, ESPMode::ThreadSafe>();
			const FTCHARToUTF8 Utf8Metadata(**InFrameMetadata);
			UserData->Metadata.Append(Utf8Metadata.Get(), Utf8Metadata.Length() + 1);
			CachedFrameMetadata = *InFrameMetadata;
			CachedFrameUserData = UserData;
		}
		return CachedFrameUserData;
	}

	/** Copies a metadata frame to send at the next exchange. Game thread. Returns false if too many already wait. */
	bool QueueMetadata(const FString& InData, int64 InNDITimecode)
	{
		const FTCHARToUTF8 Utf8Data(*InData);
		TArray<ANSICHAR> Data;
		Data.Append(Utf8Data.Get(), Utf8Data.Length() + 1);

		FScopeLock ExchangeLock(&ExchangeCriticalSection);
		if (PendingMetadata.Num() >= UE::NDIMediaCapture::Private::MaxPendingMetadata)
		{
			return false;
		}
		PendingMetadata.Emplace(MoveTemp(Data), InNDITimecode);
		return true;
	}

	/**
	 * Sends the queued metadata frames and reads what the receivers sent, with the capture's CaptureInstanceCriticalSection
	 * held. Called on the capture thread after each video frame, so the game thread never waits for a video send, and on
	 * the game thread when no frame holds the lock.
	 */
	void ExchangeMetadata()
	{
		TArray<TPair<TArray<ANSICHAR>, int64>> MetadataToSend;
		{
			FScopeLock ExchangeLock(&ExchangeCriticalSection);
			MetadataToSend = MoveTemp(PendingMetadata);
			PendingMetadata.Reset();
		}

		for (TPair<TArray<ANSICHAR>, int64>& Metadata : MetadataToSend)
		{
			NDIlib_metadata_frame_t MetadataFrame;
			MetadataFrame.length = Metadata.Key.Num();
			MetadataFrame.timecode = Metadata.Value;
			MetadataFrame.p_data = Metadata.Key.GetData();
			NDILib->send_send_metadata(Sender, &MetadataFrame);
		}

		TArray<TPair<FString, int64>> Received;
		for (int32 NumFrames = 0; NumFrames < UE::NDIMediaCapture::Private::MaxReceivedPerExchange; ++NumFrames)
		{
			NDIlib_metadata_frame_t MetadataFrame;
			const NDIlib_frame_type_e FrameType = NDILib->send_capture(Sender, &MetadataFrame, 0);

			if (FrameType == NDIlib_frame_type_metadata)
			{
				// Read up to the terminator the runtime always adds, since length can be 0, and may or may not count it.
				Received.Emplace(FString(UTF8_TO_TCHAR(MetadataFrame.p_data)), MetadataFrame.timecode);
				NDILib->send_free_metadata(Sender, &MetadataFrame);
			}
			else if (FrameType != NDIlib_frame_type_status_change)
			{
				break;
			}
		}

		NDIlib_tally_t Tally;
		NDILib->send_get_tally(Sender, &Tally, 0);
		const int32 Connections = FMath::Max(0, NDILib->send_get_no_connections(Sender, 0));

		FScopeLock ExchangeLock(&ExchangeCriticalSection);
		ReceivedMetadata.Append(MoveTemp(Received));
		bReceivedOnProgram = Tally.on_program;
		bReceivedOnPreview = Tally.on_preview;
		ReceivedNumConnections = Connections;
	}

	/** Takes what the receivers sent, and updates the tally and connection count. Game thread. */
	void TakeReceived(TArray<TPair<FString, int64>>& OutMetadata)
	{
		FScopeLock ExchangeLock(&ExchangeCriticalSection);
		OutMetadata.Append(MoveTemp(ReceivedMetadata));
		ReceivedMetadata.Reset();
		bOnProgram = bReceivedOnProgram;
		bOnPreview = bReceivedOnPreview;
		NumConnections = ReceivedNumConnections;
	}

public:
	TSharedPtr<FNDIMediaRuntimeLibrary> NDILibHandle;
	const NDIlib_v5* NDILib = nullptr;

	/** Keep track of full sender name: "groupname_sourcename" for error handling purposes. */
	FString FullSenderName;
	
	NDIlib_send_instance_t Sender = nullptr;
	FFrameRate FrameRate;
	EMediaIOOutputType OutputType = EMediaIOOutputType::Fill;

	/** By default send async because it is the recommended way in the SDK. */
	bool bAsyncSend = true;

	/** Circular buffer of Video Frames. */
	TArray<TUniquePtr<FVideoFrameBuffer>> VideoFrameBuffers;
	int32 VideoFrameBufferCurrentIndex = 0;

	/** Circular buffer of Audio Frames. */
	TArray<TUniquePtr<FAudioFrameBuffer>> AudioFrameBuffers;
	int32 AudioFrameBufferCurrentIndex = 0;

	/** Holds an audio output that will receive samples from the media io core subsystem. */
	TSharedPtr<FMediaIOAudioOutput> AudioOutput;

	bool bSendAudioOnlyIfReceiversConnected = true;

	/** The output the capture started with, kept even if the capture's MediaOutput changes. Game thread only. */
	TWeakObjectPtr<UNDIMediaOutput> CapturedMediaOutput;

	/** The frame metadata last converted for GetCaptureFrameUserData_GameThread, and its conversion. Game thread only. */
	FString CachedFrameMetadata;
	TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> CachedFrameUserData;

	/** Tally and connection count as of the last TakeReceived. Game thread only. */
	bool bOnProgram = false;
	bool bOnPreview = false;
	int32 NumConnections = 0;

	/** Guards the members below, which the game thread and the capture thread exchange. Never held while sending video. */
	FCriticalSection ExchangeCriticalSection;

	/** UTF-8 metadata frames, with their terminator, and their NDI timecodes, waiting for the next exchange. */
	TArray<TPair<TArray<ANSICHAR>, int64>> PendingMetadata;

	/** What the last exchanges read from the receivers, waiting for TakeReceived. */
	TArray<TPair<FString, int64>> ReceivedMetadata;
	bool bReceivedOnProgram = false;
	bool bReceivedOnPreview = false;
	int32 ReceivedNumConnections = 0;
};

UNDIMediaCapture::~UNDIMediaCapture()
{
	FScopeLock ScopeLock(&CaptureInstanceCriticalSection);
	delete CaptureInstance;
	CaptureInstance = nullptr;
}

void UNDIMediaCapture::OnFrameCaptured_RenderingThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, void* InBuffer, int32 Width, int32 Height, int32 BytesPerRow)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UNDIMediaCapture::OnFrameCaptured_RenderingThread);
	FScopeLock ScopeLock(&CaptureInstanceCriticalSection);
	if (CaptureInstance)
	{
		CaptureInstance->SendVideoFrame(InBaseData, InUserData, InBuffer, Width, Height, BytesPerRow);
	}
}

void UNDIMediaCapture::OnFrameCaptured_AnyThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData,  const FMediaCaptureResourceData& InResourceData)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UNDIMediaCapture::OnFrameCaptured_AnyThread);
	FScopeLock ScopeLock(&CaptureInstanceCriticalSection);
	if (CaptureInstance)
	{
		CaptureInstance->SendVideoFrame(InBaseData, InUserData, InResourceData.Buffer, InResourceData.Width, InResourceData.Height, InResourceData.BytesPerRow);
	}
}

bool UNDIMediaCapture::InitializeCapture()
{
	return true;
}

bool UNDIMediaCapture::PostInitializeCaptureViewport(TSharedPtr<FSceneViewport>& InSceneViewport)
{
	const bool bSuccess = StartNewCapture();
	if (bSuccess)
	{
		UE_LOGF(LogNDIMedia, Log, "Media Capture Started: Scene Viewport (%d x %d).", 
			InSceneViewport->GetSize().X, InSceneViewport->GetSize().Y);
	}
	return bSuccess;
}

bool UNDIMediaCapture::PostInitializeCaptureRenderTarget(UTextureRenderTarget2D* InRenderTarget)
{
	const bool bSuccess = StartNewCapture();
	if (bSuccess)
	{
		UE_LOGF(LogNDIMedia, Log, "Media Capture Started: Render Target (%d x %d).", 
			InRenderTarget->SizeX, InRenderTarget->SizeY);
	}
	return bSuccess;
}

bool UNDIMediaCapture::PostInitializeCaptureRHIResource(const FRHICaptureResourceDescription& InResourceDescription)
{
	const bool bSuccess = StartNewCapture();
	if (bSuccess)
	{
		UE_LOGF(LogNDIMedia, Log, "Media Capture Started: Render Target (%d x %d).", 
			InResourceDescription.ResourceSize.X, InResourceDescription.ResourceSize.Y);
	}
	return bSuccess;
}

bool UNDIMediaCapture::PostInitializeCaptureMediaTexture(UMediaTexture* InMediaTexture)
{
	const bool bSuccess = StartNewCapture();
	if (bSuccess)
	{
		UE_LOGF(LogNDIMedia, Log, "Media Capture Started: Media Texture (%d x %d).", 
			InMediaTexture->GetWidth(), InMediaTexture->GetHeight());
	}
	return bSuccess;
}

bool UNDIMediaCapture::UpdateAudioDeviceImpl(const FAudioDeviceHandle& InAudioDeviceHandle)
{
	FScopeLock ScopeLock(&CaptureInstanceCriticalSection);
	if (CaptureInstance)
	{
		if (const UNDIMediaOutput* NdiMediaOutput = Cast<UNDIMediaOutput>(MediaOutput))
		{
			return CaptureInstance->UpdateAudioOutput(InAudioDeviceHandle, *NdiMediaOutput);
		}
	}
	return false;
}

void UNDIMediaCapture::StopCaptureImpl(bool /*bAllowPendingFrameToBeProcess*/)
{
	TRACE_BOOKMARK(TEXT("NDIMediaCapture::StopCapture"));

	UNDIMediaSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UNDIMediaSubsystem>() : nullptr;
	if (Subsystem)
	{
		Subsystem->RemoveCapture(this);
	}

	TArray<TPair<FString, int64>> Received;
	UNDIMediaOutput* NDIMediaOutput = nullptr;
	{
		FScopeLock ScopeLock(&CaptureInstanceCriticalSection);

		if (CaptureInstance)
		{
			// Metadata SendMetadata accepted goes out before the sender is destroyed, and metadata the receivers sent is
			// still broadcast, also when the capture restarts after a size change.
			if (CaptureInstance->Sender)
			{
				CaptureInstance->ExchangeMetadata();
			}
			CaptureInstance->TakeReceived(Received);
			NDIMediaOutput = CaptureInstance->CapturedMediaOutput.Get();
		}

		delete CaptureInstance;
		CaptureInstance = nullptr;
	}

	if (Subsystem && NDIMediaOutput && !Received.IsEmpty())
	{
		Subsystem->AddReceivedMetadata(NDIMediaOutput, MoveTemp(Received));
	}
}

bool UNDIMediaCapture::SupportsAnyThreadCapture() const
{
#if PLATFORM_MAC
	// On Mac, Media Capture must capture cpu frames on the render thread.
	// This is because MediaCapture Lock_Unsafe uses RHIMapStagingSurface
	// which needs to run on the rendering thread with Metal.
	return false;
#else  // PLATFORM_MAC
	return true;
#endif // PLATFORM_MAC
}


TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> UNDIMediaCapture::GetCaptureFrameUserData_GameThread()
{
	const UNDIMediaSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UNDIMediaSubsystem>() : nullptr;
	if (!CaptureInstance || !Subsystem)
	{
		return nullptr;
	}

	// Taken on the game thread with each frame, so the metadata goes out with the frame it was set for.
	return CaptureInstance->GetFrameUserData(Subsystem->FindFrameMetadata(CaptureInstance->CapturedMediaOutput.Get()));
}

UNDIMediaOutput* UNDIMediaCapture::GetCapturedMediaOutput() const
{
	return CaptureInstance ? CaptureInstance->CapturedMediaOutput.Get() : nullptr;
}

bool UNDIMediaCapture::SendMetadata(const FString& InData, int64 InNDITimecode)
{
	if (GetState() != EMediaCaptureState::Capturing || !CaptureInstance)
	{
		return false;
	}
	return CaptureInstance->QueueMetadata(InData, InNDITimecode);
}

void UNDIMediaCapture::PollReceivers(TArray<TPair<FString, int64>>& OutMetadata)
{
	if (!CaptureInstance)
	{
		return;
	}

	{
		FScopeTryLock ScopeLock(&CaptureInstanceCriticalSection);
		if (ScopeLock.IsLocked() && CaptureInstance->Sender)
		{
			CaptureInstance->ExchangeMetadata();
		}
	}

	CaptureInstance->TakeReceived(OutMetadata);
}

bool UNDIMediaCapture::GetTally(bool& bOutOnProgram, bool& bOutOnPreview) const
{
	if (GetState() != EMediaCaptureState::Capturing || !CaptureInstance)
	{
		return false;
	}
	bOutOnProgram = CaptureInstance->bOnProgram;
	bOutOnPreview = CaptureInstance->bOnPreview;
	return true;
}

int32 UNDIMediaCapture::GetNumConnections() const
{
	return GetState() == EMediaCaptureState::Capturing && CaptureInstance ? CaptureInstance->NumConnections : 0;
}

#if WITH_EDITOR
bool UNDIMediaCapture::ShouldAutoRecordCaptureStartedEvent() const
{
	// NDI starts its captures asynchronously, so RecordCaptureStartedEvent will be called manually
	return false;
}

FString UNDIMediaCapture::GetAnalyticsEventPrefix() const
{
	return TEXT("MediaFramework.NDI");
}
#endif

bool UNDIMediaCapture::StartNewCapture()
{
	TRACE_BOOKMARK(TEXT("NDIMediaCapture::StartNewCapture"));
	{
		FScopeLock ScopeLock(&CaptureInstanceCriticalSection);

		delete CaptureInstance;
		CaptureInstance = nullptr;

		if (UNDIMediaOutput* NDIMediaOutput = Cast<UNDIMediaOutput>(MediaOutput))
		{
			CaptureInstance = new FNDICaptureInstance(FNDIMediaModule::GetNDIRuntimeLibrary(), *NDIMediaOutput);

			// Validate that the sender has been created.
			if (CaptureInstance->Sender)
			{
				CaptureInstance->UpdateAudioOutput(AudioDeviceHandle, *NDIMediaOutput);

				// Before Capturing is broadcast, so its listeners can already reach this capture through the subsystem.
				CaptureInstance->CapturedMediaOutput = NDIMediaOutput;
				if (UNDIMediaSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UNDIMediaSubsystem>() : nullptr)
				{
					Subsystem->AddCapture(this);
				}
				SetState(EMediaCaptureState::Capturing);

#if WITH_EDITOR
				RecordCaptureStartedEvent();
#endif

				return true;
			}
		}
		else
		{
			UE_LOGF(LogNDIMedia, Error, "Internal Error: Media Capture's associated Media Output is not of type \"UNDIMediaOutput\".");
		}
	}

	return false;
}
