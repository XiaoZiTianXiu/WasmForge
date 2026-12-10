// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/FrameRate.h"
#include "Misc/Timecode.h"
#include "NDISourceSettings.h"
#include "NDIMediaAPI.h"
#include "NDIMediaReceiverPerformanceData.h"
#include "Templates/SharedPointer.h"

#include <atomic>

class FNDIMediaRuntimeLibrary;

/**
 * An NDI receive instance, destroyed once neither its receiver nor any video frame received from it still uses it.
 */
class FNDIReceiveInstance
{
public:
	FNDIReceiveInstance(const TSharedPtr<FNDIMediaRuntimeLibrary>& InNdiLib, NDIlib_recv_instance_t InInstance);
	~FNDIReceiveInstance();

	FNDIReceiveInstance(const FNDIReceiveInstance&) = delete;
	FNDIReceiveInstance& operator=(const FNDIReceiveInstance&) = delete;

	NDIlib_recv_instance_t Get() const
	{
		return Instance;
	}

	FNDIMediaRuntimeLibrary* GetNdiLib() const
	{
		return NdiLib.Get();
	}

private:
	TSharedPtr<FNDIMediaRuntimeLibrary> NdiLib;
	NDIlib_recv_instance_t Instance = nullptr;
};

/**
 * A video frame received from the NDI runtime, whose buffers can be used for as long as the frame is referenced. The
 * frame goes back to the runtime when the last reference goes, on whichever thread that is.
 */
class FNDIReceivedVideoFrame
{
public:
	FNDIReceivedVideoFrame(const TSharedRef<FNDIReceiveInstance>& InInstance, const NDIlib_video_frame_v2_t& InFrame);
	~FNDIReceivedVideoFrame();

	FNDIReceivedVideoFrame(const FNDIReceivedVideoFrame&) = delete;
	FNDIReceivedVideoFrame& operator=(const FNDIReceivedVideoFrame&) = delete;

	const NDIlib_video_frame_v2_t& Get() const
	{
		return Frame;
	}

private:
	TSharedRef<FNDIReceiveInstance> Instance;
	NDIlib_video_frame_v2_t Frame;
};

/**
 * A Media object representing the NDI Receiver for being able to receive Audio, Video, and Metadata over an NDI stream.
 */
class FNDIStreamReceiver : public TSharedFromThis<FNDIStreamReceiver>
{
public:
	explicit FNDIStreamReceiver(const TSharedPtr<FNDIMediaRuntimeLibrary>& InNdiLib);
	~FNDIStreamReceiver();

	/** Receiver's capture mode indicate how the receiver is going to call FetchVideo/Audio. */
	enum class ECaptureMode
	{
		/** The user of the receiver manually triggers capturing frames through FetchVideo/Audio() */
		Manual,	
		/** The receiver automatically captures frames every engine render frame (in the render thread) */
		OnEndFrameRT,
	};

	/**
	 * Initialize the stream receiver.
	 * If the source settings are valid, it will start the connection.
	 * @return false if the receiver or the connection could not be created.
	 */
	bool Initialize(const FNDISourceSettings& InSourceSettings, ECaptureMode InCaptureMode);

	/**
	 * Attempt to (re-)start the connection
	 * @return false if no receiver could be created, in which case the existing connection is kept.
	 */
	bool StartConnection();

	/**
	 * Stop the connection
	 */
	void StopConnection();

	/**
	 * Attempts to change the connection to another NDI sender source
	 * @return false if the new connection could not be made, in which case the receiver keeps its
	 * previous connection and settings.
	 */
	bool ChangeConnection(const FNDISourceSettings& InSourceSettings);

	/** Peek the audio stream to retrieve the number of audio channels. */
	int32 GetAudioChannels();

	/** Sets whether the timecode should be synced to the Source Timecode value or the engine's. */
	void SetSyncTimecodeToSource(bool bInSyncTimecodeToSource);

	/**
	 * This will send a metadata frame to the sender
	 * The data is expected to be valid XML
	 * @param InTimecode NDI timecode in 100 ns intervals, or NDIlib_send_timecode_synthesize to let the runtime pick one.
	 * @return false if the receiver is not connected to a sender.
	 */
	bool SendMetadataFrame(const FString& InData, int64 InTimecode);

	/**
	 * Attempts to immediately stop receiving frames.
	 */
	void Shutdown();
	
	/**
	 * Attempts to capture a frame from the connected source.  If a new frame is captured, broadcast it to
	 * interested receivers through the receive event.  Returns true if new data was captured.
	 * @param InTime Engine provided Sample time
	 */
	bool FetchVideo(const FTimespan& InTime);
	bool FetchAudio(const FTimespan& InTime);
	bool FetchMetadata(const FTimespan& InTime);

	/** Returns the current framerate of the connected source */
	FFrameRate GetCurrentFrameRate() const;

	/** Returns the current resolution of the connected source */
	FIntPoint GetCurrentResolution() const;

	/** Returns the current timecode of the connected source */
	FTimecode GetCurrentTimecode() const;

	/** Converts an NDI frame timecode, in 100 ns intervals, the same way the timecode of received video frames is converted. */
	FTimecode ConvertTimecode(int64 InNdiTimecode) const;

	/** Returns the current connection information of the connected source */
	const FNDISourceSettings& GetCurrentSourceSettings() const;

	/** Returns the current performance data of the receiver while connected to the source */
	FNDIMediaReceiverPerformanceData GetPerformanceData() const;

	/** Returns a value indicating whether this object is currently connected to the sender source */
	bool GetIsCurrentlyConnected() const;

	/** Whether video and audio are captured with the NDI frame sync, which expects to be called at the rate frames are shown. */
	bool IsUsingFrameSync() const
	{
		return bUseFrameSync;
	}

	/** Returns the current reference to the ndi runtime library used to create the receiver */
	FNDIMediaRuntimeLibrary* GetNdiLib() const
	{
		return NdiLib.Get();
	}

	/**
	 * Delegate called when the source is connected.
	 * @remark Called from the main thread.
	 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnConnected, FNDIStreamReceiver*)
	FOnConnected OnConnected;

	/**
	 * Delegate called when the source is disconnected
	 * @remark Called from the main thread.
	 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnDisconnected, FNDIStreamReceiver*)
	FOnDisconnected OnDisconnected;

	/**
	 * Delegate called when a video frame is received. The last parameter, when set, can be kept to use the frame's buffers
	 * after the call; otherwise they are only valid during it.
	 */
	DECLARE_TS_MULTICAST_DELEGATE_FourParams(FOnVideoFrameReceived, FNDIStreamReceiver*, const NDIlib_video_frame_v2_t&, const FTimespan&, const TSharedPtr<FNDIReceivedVideoFrame>&)
	FOnVideoFrameReceived OnVideoFrameReceived;

	/** Delegate called when an audio frame is received. */
	DECLARE_TS_MULTICAST_DELEGATE_ThreeParams(FOnAudioFrameReceived, FNDIStreamReceiver*, const NDIlib_audio_frame_v2_t&, const FTimespan&)
	FOnAudioFrameReceived OnAudioFrameReceived;

	/** Delegate called when a metadata frame is received. */
	DECLARE_TS_MULTICAST_DELEGATE_ThreeParams(FOnMetadataFrameReceived, FNDIStreamReceiver*, const NDIlib_metadata_frame_t&, const FTimespan&)
	FOnMetadataFrameReceived OnMetadataFrameReceived;

	/** Delegate called when metadata is received (either from a metadata frame or attached to a video frame). */
	DECLARE_TS_MULTICAST_DELEGATE_ThreeParams(FOnMetaDataReceived, FNDIStreamReceiver* /*InReceiver*/, FString /*InData*/, bool /*bInAttachedToVideoFrame*/);
	FOnMetaDataReceived OnMetaDataReceived;

private:
	/**
	 * Update the connection status and broadcast the events to delegates (OnConnected or OnDisconnected).
	 * @param bInConnected New connection status.
	 * @param bInDelayBroadcastEvents Broadcast events in game thread (if called from render thread).
	 */
	void SetIsCurrentlyConnected(bool bInConnected, bool bInDelayBroadcastEvents = true);

	/** Gathers the performance metrics of the connection to the remote source. */
	void GatherPerformanceMetrics();

	/** Makes InInstance the receive instance, destroyed once no frame received from it is still used. */
	void SetReceiveInstance(NDIlib_recv_instance_t InInstance);

	/** Disconnects and lets go of the receive instance. */
	void ReleaseReceiveInstance();

private:
	/** The current frame count, seconds, minutes, and hours in time-code notation */
	FTimecode Timecode;

	/** The desired number of frames (per second) for video to be displayed. Matches the value Shutdown resets to until a video frame sets it. */
	FFrameRate FrameRate = FFrameRate(60, 1);

	/** The width and height of the last received video frame */
	FIntPoint Resolution;

	/** Indicates whether the timecode should be synced to the Source Timecode value */
	bool bSyncTimecodeToSource = true;

	/** Enables the use of frame sync.  */
	bool bUseFrameSync = false;

	/** Information describing detailed information about the sender this receiver is currently connected to */
	FNDISourceSettings SourceSettings;

	/** Information describing detailed information about the receiver performance when connected to an NDI? sender */
	FNDIMediaReceiverPerformanceData PerformanceData;

	/** Keep track of the last VideoFrame timestamp received. Used to detect new frame. */
	int64_t LastFrameTimestamp = 0;

	/** Keep track of the last VideoFrame format type received. Used to detect new frame. */
	NDIlib_frame_format_type_e LastFrameFormatType = NDIlib_frame_format_type_max;

	/** Keep track of the last AudioFrame's num audio channel received. */
	int32 LastNumAudioChannels = 0;

	/** Keep track of the current connection status with the source. Read without ConnectionSyncContext before taking it. */
	std::atomic<bool> bIsCurrentlyConnected = false;

	/** Reference to the ndi runtime library used to create the receiver and frame sync instances. */
	TSharedPtr<FNDIMediaRuntimeLibrary> NdiLib;

	/** NDI receiver instance */
	NDIlib_recv_instance_t ReceiveInstance = nullptr;

	/** Owns ReceiveInstance, shared with the frames received from it that are still used. */
	TSharedPtr<FNDIReceiveInstance> ReceiveInstanceOwner;

	/** NDI FrameSync instance */
	NDIlib_framesync_instance_t FrameSyncInstance = nullptr;

	/** Critical section for VideoFrame processing related members. */
	mutable FCriticalSection RenderSyncContext;

	/** Critical section for AudioFrame processing related members. */
	FCriticalSection AudioSyncContext;

	/** Critical section for Metadata frame processing related members. */
	FCriticalSection MetadataSyncContext;

	/** Critical section for current connection status (bIsCurrentlyConnected). */
	FCriticalSection ConnectionSyncContext;

	/**
	 * Critical section for FrameRate, bSyncTimecodeToSource, Timecode and Resolution, which are read on other threads than
	 * the one receiving video. Never held while taking another lock.
	 */
	mutable FCriticalSection TimecodeSyncContext;

	/** Handle for the frame end render thread delegate. */
	FDelegateHandle FrameEndRTHandle;
};