// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Encoder/ITmvMediaMuxer.h"
#include "Encoder/ITmvMediaMuxerFactory.h"
#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "Templates/SharedPointer.h"

namespace UE::TmvMedia::Wmf
{
	/**
	 * MP4 muxer that encodes as it muxes, with Media Foundation: H.264 video from BGRA8 frames (FTmvMediaBgra8EncoderOptions)
	 * and AAC audio decoded from FTmvMediaMuxerConfig::AudioSourceFilename.
	 *
	 * A worker thread owns the sink writer for the whole run (Media Foundation objects stay on the thread that made them),
	 * requests frames in order, and writes the audio interleaved by time. It finishes the file before reporting Finished,
	 * so Finalize only joins it.
	 */
	class FTmvMediaWmfMp4Muxer : public ITmvMediaMuxer, public TSharedFromThis<FTmvMediaWmfMp4Muxer, ESPMode::ThreadSafe>
	{
	public:
		FTmvMediaWmfMp4Muxer();
		virtual ~FTmvMediaWmfMp4Muxer() override;

		//~ Begin ITmvMediaMuxer
		virtual ETmvMediaContainerResult Configure(const FTmvMediaMuxerConfig& InConfig) override;
		virtual int32 AddTrack(const FTmvMediaMuxerTrackConfig& InTrackConfig) override;
		virtual ETmvMediaContainerResult Start(FSampleRequestDelegate InSampleRequestDelegate, FStatusDelegate InStatusDelegate) override;
		virtual ETmvMediaContainerResult AddSample(int32 InTrackIndex, const FTmvMediaMuxerSample& InSample) override;
		virtual ETmvMediaContainerResult Finalize() override;
		virtual FString GetLastError() const override;
		//~ End ITmvMediaMuxer

	private:
		/** One received frame, copied: the caller's data is gone once AddSample returns. */
		struct FFrame
		{
			TArray64<uint8> Data;
			bool bIsFinal = false;
		};

		/** The worker thread's whole run. Returns false on failure, with LastError set. */
		bool Run();

		/** Blocks until frame InSampleNumber arrives or the muxer is aborted. Returns false on abort. */
		bool WaitForFrame(uint32 InSampleNumber, FFrame& OutFrame);

		void SetError(const FString& InError);

		FTmvMediaMuxerConfig Config;
		FTmvMediaMuxerTrackConfig VideoTrack;
		bool bHasVideoTrack = false;

		FSampleRequestDelegate SampleRequestDelegate;
		FStatusDelegate StatusDelegate;

		mutable FCriticalSection Lock;
		TMap<uint32, FFrame> ReceivedFrames;
		FString LastError;
		std::atomic<bool> bAbort = false;
		bool bSucceeded = false;
		/** Set once Run created the output file. */
		bool bOutputCreated = false;

		FEventRef FrameArrived;
		FEventRef WorkerDone;
		std::atomic<bool> bWorkerRunning = false;
	};

	class FTmvMediaWmfMp4MuxerFactory : public ITmvMediaMuxerFactory
	{
	public:
		//~ Begin ITmvMediaMuxerFactory
		virtual FName GetName() const override;
		virtual FText GetDisplayName() const override;
		virtual TArray<FString> GetSupportedContainerFormats() const override;
		virtual FString GetFileExtension() const override;
		virtual TSharedPtr<ITmvMediaMuxer, ESPMode::ThreadSafe> CreateMuxer() override;
		//~ End ITmvMediaMuxerFactory
	};
}
