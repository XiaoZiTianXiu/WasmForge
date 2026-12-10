// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/FrameRate.h"
#include "Misc/Optional.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "UObject/StrongObjectPtr.h"

class FJsonObject;
struct FTmvMediaTranscodeListItem;

/**
 * Media jobs: the video work Unreal Canvas used to hand to ffmpeg (transcode, trim, transform, encode an image sequence,
 * extract a frame), run on the TMV transcoder instead. Unreal Canvas starts one with the MediaJobStart tool and polls it by
 * id (see UnrealCanvasMediaTools.h for the parameters).
 */
namespace UE::UnrealCanvasBridge::Media
{
	/** What a media job writes. */
	enum class EMediaOutputKind : uint8
	{
		/** One video file: mp4 or tmv. */
		Video,
		/** One still, the first frame read. */
		Image,
		/** One still per frame, into a directory. */
		ImageSequence,
		/** The input's first audio track alone, as a 16-bit PCM wav. */
		Audio,
	};

	/** A media job as Unreal Canvas asks for it, validated. */
	struct FMediaJobRequest
	{
		/** A media file, or an image sequence's printf-style pattern (frames/frame_%06d.png). */
		FString InputPath;
		bool bInputIsSequence = false;
		FFrameRate SequenceFrameRate = FFrameRate(24, 1);

		/** The file to write, or the directory of an image sequence. */
		FString OutputPath;
		/** An output image sequence's file pattern, frame_%06d.png. */
		FString OutputPattern;
		EMediaOutputKind OutputKind = EMediaOutputKind::Video;
		/** Lower case, no dot: mp4, tmv, png, jpg, bmp, tga. */
		FString OutputExtension;

		TOptional<FTmvMediaTranscodeTransform> Transform;
		/** Drawn over each frame after the transform, on its canvas. */
		TOptional<FTmvMediaTranscodeOverlay> Overlay;
		TOptional<double> TrimStartSeconds;
		TOptional<double> TrimDurationSeconds;
		TOptional<FFrameRate> OutputFrameRate;

		/** Carry the input's audio (or AudioInputPath's) into a video output. */
		bool bAudio = true;
		FString AudioInputPath;
		/** The part of AudioInputPath the output carries; without it, the trim's, else all of it. */
		TOptional<double> AudioTrimStartSeconds;
		TOptional<double> AudioTrimDurationSeconds;
	};

	/** Reads MediaJobStart's parameters. */
	bool ParseMediaJobRequest(const FJsonObject& InParams, FMediaJobRequest& OutRequest, FString& OutError);

	/**
	 * Builds the transcode job item for a request. A single file is written under InStagingDir and moved into place
	 * once the job succeeds, so a failed job never leaves a partial file at the output path.
	 */
	bool BuildTranscodeItem(const FMediaJobRequest& InRequest, const FString& InStagingDir, FTmvMediaTranscodeListItem& OutItem, FString& OutError);

	/** Frame rate for a frames-per-second number: the NTSC rates become their exact N*1000/1001. */
	FFrameRate MakeFrameRate(double InFramesPerSecond);

	enum class EMediaJobState : uint8
	{
		Running,
		Done,
		Failed,
		Cancelled,
	};

	const TCHAR* LexToString(EMediaJobState InState);

	struct FMediaJobStatus
	{
		EMediaJobState State = EMediaJobState::Running;
		/** 0 to 1. */
		float Progress = 0.0f;
		/** Files written, once done. */
		TArray<FString> Outputs;
		FString Error;
	};

	/** Runs media jobs on the TMV transcoder and reports on them by id. Game thread only. */
	class FMediaJobs
	{
	public:
		static FMediaJobs& Get();

		/** Starts a job. Returns its id, or an empty string with OutError set. */
		FString Start(const FMediaJobRequest& InRequest, FString& OutError);

		/** Returns false for an id this session never started (or forgot, long after it finished). */
		bool GetStatus(const FString& InJobId, FMediaJobStatus& OutStatus) const;

		/** Stops a running job. Returns false if the id is unknown or the job already finished. */
		bool Cancel(const FString& InJobId);

		/** Whether any job is running: the editor must not throttle while one does, see Start. */
		bool IsAnyRunning() const;

	private:
		struct FEntry
		{
			FMediaJobRequest Request;
			FString StagingDir;
			TStrongObjectPtr<UTmvMediaTranscodeJob> Job;
			FMediaJobStatus Status;
			double FinishedTime = 0.0;
		};

		void OnJobFinished(const FString& InJobId);

		/** Starts an audio-only job, which runs on a worker rather than the transcoder. */
		void StartAudioJob(const FString& InJobId, const FMediaJobRequest& InRequest);

		/** Settles an audio-only job with its worker's outcome. Game thread. */
		void OnAudioJobFinished(const FString& InJobId, bool bInSucceeded, const FString& InError);

		/** Moves what the job wrote to where the request wants it. */
		bool CollectOutputs(FEntry& InOutEntry, FString& OutError);

		/** Drops entries finished long ago. */
		void Prune();

		TMap<FString, FEntry> Entries;
		bool bThrottleOptOutRegistered = false;
	};
}
