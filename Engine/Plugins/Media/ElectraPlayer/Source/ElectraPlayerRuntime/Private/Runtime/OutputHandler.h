// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Templates/PimplPtr.h"
#include "IMediaTimeSource.h"
#include "MediaSamples.h"
#include "HAL/PlatformTime.h"

#include "ElectraTextureSample.h"
#include "IElectraAudioSample.h"

#include "PlayerClock.h"
#include "ParameterDictionary.h"

#include <atomic>

namespace Electra
{

	class IOutputHandlerBase
	{
	public:

		enum class EType
		{
			Video,
			Audio
		};
		IOutputHandlerBase() = delete;
		IOutputHandlerBase(EType InType)
			: HandlerType(InType)
		{ }

		virtual ~IOutputHandlerBase() = default;

		virtual void SetMediaSamples(TSharedPtr<FMediaSamples, ESPMode::ThreadSafe> InMediaSamples)
		{
			CurrentMediaSamples = MoveTemp(InMediaSamples);
		}

		virtual bool PreparePool(const FParamDict& InParameters) = 0;
		virtual void ClosePool() = 0;
		virtual const FParamDict& GetPoolProperties() = 0;

		virtual void SetClock(TSharedPtr<IMediaRenderClock, ESPMode::ThreadSafe> InClock) = 0;

		virtual void StartOutput() = 0;
		virtual void StopOutput() = 0;
		virtual void Flush() = 0;

		enum class EProtectionLevel
		{
			Off,
			Blur,
			Static,
			Full
		};
		virtual void SetProtectionLevel(EProtectionLevel InProtectionLevel) = 0;

		enum class EBufferResult
		{
			Ok,
			NoBuffer
		};

		struct FEnqueuedSampleInfo
		{
			FMediaTimeStamp Timestamp;
			FTimespan Duration;
			uint64 SampleID;
			bool bIsDummy;
		};

		virtual FTimespan GetEnqueuedSampleDuration() = 0;
		virtual void GetEnqueuedSampleInfo(TArray<FEnqueuedSampleInfo>& OutOptionalSampleInfos) = 0;

		struct FLoopTrackedSample
		{
			FMediaTimeStamp Timestamp;
			double AddedAt {0.0};
			double ActivatedAt {0.0};
		};
		TOptional<FLoopTrackedSample> GetNextPendingLoopSampleInfo()
		{
			FScopeLock lock(&LoopTracker.LoopSampleInfoLock);
			return LoopTracker.NextPendingLoopSampleInfo;
		}
		TOptional<FLoopTrackedSample> GetMostRecentCommittedLoopSampleInfo()
		{
			FScopeLock lock(&LoopTracker.LoopSampleInfoLock);
			return LoopTracker.MostRecentCommittedLoopSampleInfo;
		}

	protected:
		TSharedPtr<FMediaSamples, ESPMode::ThreadSafe> CurrentMediaSamples;
		EType HandlerType;
		EProtectionLevel ProtectionLevel = EProtectionLevel::Off;

		struct FLoopTracking
		{
			void Reset()
			{
				LoopSampleInfoLock.Lock();
				LoopSamplesInQueue.Empty();
				LoopTrackingSample.Reset();
				NextPendingLoopSampleInfo.Reset();
				MostRecentCommittedLoopSampleInfo.Reset();
				LoopSampleInfoLock.Unlock();
			}
			void TrackNextLoopSample(const FLoopTrackedSample& InSample)
			{
				FScopeLock lock(&LoopSampleInfoLock);
				if (!LoopTrackingSample.IsSet())
				{
					LoopTrackingSample = InSample;
					return;
				}
				// A change in sequence index requires us to dump the current values.
				// This is fine and should not happen because a sequence index change happens when
				// seeking/restarting which should have cleared everything in Flush() already.
				if (LoopTrackingSample.GetValue().Timestamp.GetSequenceIndex() != InSample.Timestamp.GetSequenceIndex())
				{
					LoopTrackingSample = InSample;
					LoopSamplesInQueue.Empty();
					NextPendingLoopSampleInfo.Reset();
					MostRecentCommittedLoopSampleInfo.Reset();
					return;
				}

				if (LoopTrackingSample.GetValue().Timestamp.GetLoopIndex() == InSample.Timestamp.GetLoopIndex())
				{
					return;
				}
				LoopTrackingSample = InSample;
				LoopSamplesInQueue.Emplace(InSample);
				NextPendingLoopSampleInfo = LoopSamplesInQueue[0];
			}
			void UpdateCommittedLoopSample(const FMediaTimeStamp& InSampleTimeAtHead, bool bAtRelease)
			{
				const double Now = FPlatformTime::Seconds();
				FScopeLock lock(&LoopSampleInfoLock);
				while(!LoopSamplesInQueue.IsEmpty())
				{
					bool bNotYet = bAtRelease ? (InSampleTimeAtHead < LoopSamplesInQueue[0].Timestamp) : (InSampleTimeAtHead <= LoopSamplesInQueue[0].Timestamp);
					if (bNotYet)
					{
						break;
					}
					MostRecentCommittedLoopSampleInfo = LoopSamplesInQueue[0];
					MostRecentCommittedLoopSampleInfo.GetValue().ActivatedAt = Now;
					LoopSamplesInQueue.RemoveAt(0);
					if (LoopSamplesInQueue.IsEmpty())
					{
						NextPendingLoopSampleInfo.Reset();
					}
					else
					{
						NextPendingLoopSampleInfo = LoopSamplesInQueue[0];
					}
				}
			}
			void UpdateCommittedLoopSample(const TSharedPtr<FMediaSamples, ESPMode::ThreadSafe>& InSamples, EType InHandlerType)
			{
				if (!InSamples.IsValid())
				{
					return;
				}
				LoopSampleInfoLock.Lock();
				bool bEmpty = LoopSamplesInQueue.IsEmpty();
				LoopSampleInfoLock.Unlock();
				if (bEmpty)
				{
					return;
				}
				TArray<TRange<FMediaTimeStamp>> TimeRanges;
				if (InHandlerType == EType::Video)
				{
					InSamples->PeekVideoSampleTimeRanges(TimeRanges);
				}
				else //if (InHandlerType == EType::Audio)
				{
					InSamples->PeekAudioSampleTimeRanges(TimeRanges);
				}
				if (!TimeRanges.IsEmpty())
				{
					UpdateCommittedLoopSample(TimeRanges[0].GetLowerBoundValue(), false);
				}
			}

			TArray<FLoopTrackedSample> LoopSamplesInQueue;
			TOptional<FLoopTrackedSample> LoopTrackingSample;

			FCriticalSection LoopSampleInfoLock;
			TOptional<FLoopTrackedSample> NextPendingLoopSampleInfo;
			TOptional<FLoopTrackedSample> MostRecentCommittedLoopSampleInfo;
		};
		FLoopTracking LoopTracker;
	};


	class FOutputHandlerVideo : public IOutputHandlerBase, public TSharedFromThis<FOutputHandlerVideo, ESPMode::ThreadSafe>
	{
	public:
		FOutputHandlerVideo();
		virtual ~FOutputHandlerVideo();

		/** Sets the texture pool from where ObtainBuffer() will get an output sample. */
		void SetOutputTexturePool(TSharedPtr<FElectraTextureSamplePool, ESPMode::ThreadSafe> InOutputTexturePool);

		bool PreparePool(const FParamDict& InParameters) override;
		void ClosePool() override;
		const FParamDict& GetPoolProperties() override;

		void SetClock(TSharedPtr<IMediaRenderClock, ESPMode::ThreadSafe> InClock) override;
		void StartOutput() override;
		void StopOutput() override;
		void Flush() override;

		void SetProtectionLevel(EProtectionLevel InProtectionLevel) override;

		FTimespan GetEnqueuedSampleDuration() override;
		void GetEnqueuedSampleInfo(TArray<FEnqueuedSampleInfo>& OutOptionalSampleInfos) override;

		bool CanReceiveOutputSample();
		EBufferResult ObtainOutputSample(FElectraTextureSamplePtr& OutTextureSample);
		enum class EReturnSampleType
		{
			SendToQueue,
			DontSendToQueue,
			DummySample
		};

		void ReturnOutputSample(FElectraTextureSamplePtr InTextureSampleToReturn, EReturnSampleType InSendToOutputQueueType);

		/** Returns the total number of video samples added to the queue. */
		uint64 GetTotalAddedSamples();
		/** Returns the total number of samples that were dropped from the queue. */
		uint64 GetTotalNumDroppedSamples();
		/** Returns the number of dropped samples since the last time this methods was called. */
		uint64 GetNewlyNumDroppedSamples(bool bInClear);

	private:
		void ReleaseSampleToPool(IElectraTextureSampleBase* InTextureSampleToReturn, uint64 InSampleID);
		void SendAllPendingSamples();
		void TrackNextLoopSample(FElectraTextureSamplePtr InNextSample);

		TSharedPtr<FElectraTextureSamplePool, ESPMode::ThreadSafe> OutputTexturePool;
		TSharedPtr<IMediaRenderClock, ESPMode::ThreadSafe> Clock;

		struct FPendingSample
		{
			FEnqueuedSampleInfo SampleInfo;
			FElectraTextureSamplePtr Sample;
		};
		FCriticalSection PendingOutputSamplesLock;
		TArray<FPendingSample> PendingOutputSamples;
		FParamDict PoolProperties;
		std::atomic<uint64> NumTotalSamplesAdded { 0 };
		std::atomic<uint64> NumTotalSamplesDropped { 0 };
		std::atomic<uint64> TotalSamplesDroppedAtLastCall { 0 };
		int32 NumOutputSamples = 0;
		bool bSendOutput = false;
		bool bDidSendFirst = false;

		FCriticalSection EnqueuedSampleInfosLock;
		TArray<FEnqueuedSampleInfo> EnqueuedSampleInfos;
		FTimespan EnqueuedSampleDuration;
		uint64 NextSampleID = 0;
	};


	class FOutputHandlerAudio : public IOutputHandlerBase, public TSharedFromThis<FOutputHandlerAudio, ESPMode::ThreadSafe>
	{
	public:
		FOutputHandlerAudio();
		virtual ~FOutputHandlerAudio();

		/** Sets the sample pool from where ObtainBuffer() will get an output sample. */
		void SetOutputAudioSamplePool(TSharedPtr<FElectraAudioSamplePool, ESPMode::ThreadSafe> InOutputAudioSamplePool);

		bool PreparePool(const FParamDict& InParameters) override;
		void ClosePool() override;
		const FParamDict& GetPoolProperties() override;

		void SetClock(TSharedPtr<IMediaRenderClock, ESPMode::ThreadSafe> InClock) override;
		void StartOutput() override;
		void StopOutput() override;
		void Flush() override;

		void SetProtectionLevel(EProtectionLevel InProtectionLevel) override;

		FTimespan GetEnqueuedSampleDuration() override;
		void GetEnqueuedSampleInfo(TArray<FEnqueuedSampleInfo>& OutOptionalSampleInfos) override;

		bool CanReceiveOutputSample();
		EBufferResult ObtainOutputSample(FElectraAudioSamplePtr& OutTextureSample);
		enum class EReturnSampleType
		{
			SendToQueue,
			DontSendToQueue,
			DummySample
		};

		void ReturnOutputSample(FElectraAudioSamplePtr InTextureSampleToReturn, EReturnSampleType InSendToOutputQueueType);

		void SetPlaybackRate(double InCurrentPlaybackRate, double InIntendedPlaybackRate, bool bInCurrentlyPaused);
		FTimeRange GetSupportedRenderRateScale();
		void SetPlayRateScale(double InNewScale);
		double GetPlayRateScale();

	private:
		// Constants used for time stretching
		const uint32 NumInterpolationSamplesAt48kHz = 60;
		const double MinPlaybackSpeed = 0.8;
		const double MaxPlaybackSpeed = 1.5;
		const double MinResampleSpeed = 0.98;
		const double MaxResampleSpeed = 1.02;

		void ProcessSampleBlock(TArray<FElectraAudioSamplePtr>& OutProcessedSampleBlocks, FElectraAudioSamplePtr InSampleBlock, double InRate);
		void ReleaseSampleToPool(FElectraAudioSample* InTextureSampleToReturn, uint64 InSampleID);
		void SendPendingSamples();
		void TrackNextLoopSample(FElectraAudioSamplePtr InNextSample);

		TSharedPtr<FElectraAudioSamplePool, ESPMode::ThreadSafe> OutputAudioSamplePool;
		TSharedPtr<IMediaRenderClock, ESPMode::ThreadSafe> Clock;

		struct FPendingSample
		{
			FEnqueuedSampleInfo SampleInfo;
			FElectraAudioSamplePtr Sample;
		};
		FCriticalSection PendingOutputSamplesLock;
		TArray<FPendingSample> PendingOutputSamples;
		FParamDict PoolProperties;
		int32 NumOutputSamples = 0;
		bool bSendOutput = false;

		double CurrentPlaybackRate = 0.0;
		double IntendedPlaybackRate = 0.0;

		FCriticalSection EnqueuedSampleInfosLock;
		TArray<FEnqueuedSampleInfo> EnqueuedSampleInfos;
		FTimespan EnqueuedSampleDuration;
		uint64 NextSampleID = 0;

		struct FAudioVars;
		TPimplPtr<FAudioVars> AudioVars;
	};


	namespace OutputHandlerOptionKeys
	{
		static const FName NumBuffers(TEXT("num_buffers"));
		static const FName PTS(TEXT("pts"));
		static const FName Duration(TEXT("duration"));
	}

} // namespace Electra
