// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "EditorSubsystem.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "TmvMediaTranscodeEditorSubsystem.generated.h"

class UMediaSource;
class UTmvMediaSourceProbe;
class UTmvMediaTranscodeJob;

/** Where a transcode job is in its life. */
UENUM(meta = (PythonType))
enum class ETmvMediaTranscodeJobState : uint8
{
	/** Queued behind the running job. */
	Pending,
	Running,
	/** Waiting for its work to stop. */
	Stopping,
	Completed,
};

/** A transcode job and its progress. */
USTRUCT(meta = (PythonType))
struct FTmvMediaTranscodeJobInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FGuid Id;

	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	UPROPERTY(meta = (PythonReadOnly))
	ETmvMediaTranscodeJobState State = ETmvMediaTranscodeJobState::Pending;

	UPROPERTY(meta = (PythonReadOnly))
	int32 ProcessedFrames = 0;

	/** 0 until the job knows how many frames it will process. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 TotalFrames = 0;

	/** Seconds since the job started, 0 while pending. */
	UPROPERTY(meta = (PythonReadOnly))
	double ElapsedSeconds = 0.0;

	/** Absolute path of the output file for a container output, or of the output directory for a file sequence. */
	UPROPERTY(meta = (PythonReadOnly))
	FString OutputPath;

	/** The media source asset made for the output. Set once a job with bMakeOutputAsset has completed. */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UMediaSource> OutputMediaSource;
};

/** Completes when a submitted transcode job completes. Completes with an error if the job fails or is cancelled. */
UCLASS(NotBlueprintType, meta = (PythonType))
class UTmvMediaTranscodeJobResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** Set on submission, to follow or cancel the job before it completes. */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid JobId;

	/** The completed job. */
	UPROPERTY(meta = (PythonReadOnly))
	FTmvMediaTranscodeJobInfo Value;

	bool SetValue(const FTmvMediaTranscodeJobInfo& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(FTmvMediaTranscodeJobInfo(InValue), Value);
	}
};

/** Completes with the frame rate a media player plays a media source's video at. Completes with an error if it can't tell. */
UCLASS(NotBlueprintType, meta = (PythonType))
class UTmvMediaFrameRateProbeResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** Name of the media player that opened the source. */
	UPROPERTY(meta = (PythonReadOnly))
	FName PlayerName;

	/** Frame rate the media player plays the video at. */
	UPROPERTY(meta = (PythonReadOnly))
	FFrameRate Value;

	bool SetValue(const FFrameRate& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(FFrameRate(InValue), Value);
	}
};

/**
 * Runs TMV transcode jobs in the editor process. Jobs run one at a time, in submission order, on the same queue as the
 * TMV Transcoder panel's jobs.
 */
UCLASS()
class UTmvMediaTranscodeEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	//~ Begin USubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem

	/** A uniquely named job with the TMV Transcoder panel's defaults for a new job: default encoder options and muxer. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	FTmvMediaTranscodeListItem MakeTranscodeJob() const;

	/**
	 * Queue a transcode job. The job is given a new id; the Id of the given job is not used.
	 * Raises if the job is not valid, or if it would make an output asset in a folder that is not writable.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	UTmvMediaTranscodeJobResult* SubmitTranscodeJob(const FTmvMediaTranscodeListItem& Job);

	/** The queued and running jobs, including those submitted from the TMV Transcoder panel. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	TArray<FTmvMediaTranscodeJobInfo> ListTranscodeJobs() const;

	/** Raises if no job with this id is queued or running. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	FTmvMediaTranscodeJobInfo GetTranscodeJob(const FGuid& JobId) const;

	/** Raises if no job with this id is queued or running. */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	void CancelTranscodeJob(const FGuid& JobId);

	/** Read a job list file, as the TMV Transcoder panel saves it and the TmvMediaTranscode commandlet reads it (-JobList). */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	TArray<FTmvMediaTranscodeListItem> LoadTranscodeJobList(const FString& FilePath) const;

	/**
	 * Read a single job file, as the TMV Transcoder panel exports a job and the TmvMediaTranscode commandlet reads it (-JobItem).
	 * The job is named after the file.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	FTmvMediaTranscodeListItem LoadTranscodeJob(const FString& FilePath) const;

	/**
	 * Read the frame rate a media player plays a media source's video at: the rate a transcode job outputs without a frame
	 * rate override. PlayerName selects the media player (e.g. "ElectraPlayer", "ImgMedia", "WmfMedia"); without it, the
	 * media framework picks one. Completes with an error if the player can't open the source or reports no frame rate.
	 * Raises if MediaSource is not set.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Media|TMV")
	UTmvMediaFrameRateProbeResult* ProbeFrameRate(UMediaSource* MediaSource, FName PlayerName = NAME_None);

private:
	void HandleRunnerJobFinished(UTmvMediaTranscodeJob* InJob);

	/** Polls the probes started from script and completes the finished ones. Returns false once none is left. */
	bool TickProbes(float InDeltaTime);

	/** Fails the results of the probes that have not finished, and stops them. */
	void CancelProbes();

	/** Results of the jobs submitted from script that have not finished, by job id. */
	UPROPERTY(Transient)
	TMap<FGuid, TObjectPtr<UTmvMediaTranscodeJobResult>> PendingResults;

	FDelegateHandle RunnerJobFinishedHandle;

	/** Probes started from script that have not finished, with their results. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UTmvMediaSourceProbe>, TObjectPtr<UTmvMediaFrameRateProbeResult>> PendingProbes;

	FTSTicker::FDelegateHandle ProbeTickerHandle;
};
