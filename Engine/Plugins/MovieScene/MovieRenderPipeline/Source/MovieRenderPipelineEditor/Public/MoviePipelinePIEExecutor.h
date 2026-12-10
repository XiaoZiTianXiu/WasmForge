// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MoviePipelineLinearExecutor.h"
#include "Logging/MessageLog.h"
#include "Misc/OutputDevice.h"
#include "MoviePipeline.h"
#include "MoviePipelinePIEExecutor.generated.h"

#define UE_API MOVIERENDERPIPELINEEDITOR_API

class FMoviePipelinePIEInitializationScreen;
class SWindow;
class UMoviePipeline;
class USetPreviewPlatformAndWaitForCompletionAction;
struct FPreviewPlatformInfo;

// These are deprecated, see OnIndividualShotWorkFinishedDelegate which contains both the job and the data actually rendered.
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnMoviePipelineIndividualJobFinishedNative, UMoviePipelineExecutorJob* /*FinishedJob*/, bool /*bSuccess*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMoviePipelineIndividualJobFinished, UMoviePipelineExecutorJob*, FinishedJob, bool, bSuccess);

// These are called right before UMoviePipeline::Initialize(). They only contain the job because no work has been done yet.
DECLARE_MULTICAST_DELEGATE_OneParam(FOnMoviePipelineIndividualJobStartedNative, UMoviePipelineExecutorJob* /*JobToStart*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMoviePipelineIndividualJobStarted, UMoviePipelineExecutorJob*, StartedJob);

/**
* This is the implementation responsible for executing the rendering of
* multiple movie pipelines in the currently running Editor process. This
* involves launching a Play in Editor session for each Movie Pipeline to
* process.
*/
UCLASS(MinimalAPI, Blueprintable)
class UMoviePipelinePIEExecutor : public UMoviePipelineLinearExecutorBase
{
	GENERATED_BODY()
	
public:
	UE_API UMoviePipelinePIEExecutor();
	UE_API virtual ~UMoviePipelinePIEExecutor() override;

public:
	/** Deprecated. Use OnIndividualJobWorkFinished instead. */
	UE_DEPRECATED(4.27, "Use OnIndividualJobWorkFinished() instead.")
	FOnMoviePipelineIndividualJobFinishedNative& OnIndividualJobFinished()
	{
		return OnIndividualJobFinishedDelegateNative;
	}

	/**
	* Native C++ event to listen to for when an individual job has been finished. A job that fails before its pipeline is
	* created (validation or PIE startup failure) still reports this, with bSuccess = false, without ever reporting OnIndividualJobStarted.
	*/
	FMoviePipelineWorkFinishedNative& OnIndividualJobWorkFinished()
	{
		return OnIndividualJobWorkFinishedDelegateNative;
	}

	/** Native C++ event to listen to for when an individual shot has been finished. Only called if the UMoviePipeline is set up correctly, see its headers for details. This usually means setting bFlushDiskWritesPerShot to true in the UMoviePipelineOutputSetting for each job before rendering. */
	FMoviePipelineWorkFinishedNative& OnIndividualShotWorkFinished()
	{
		return OnIndividualShotWorkFinishedDelegateNative;
	}

	/** Called right before the specified job is started. This is your last chance to modify the Job Properties before things are initialized from it. */
	FOnMoviePipelineIndividualJobStartedNative& OnIndividualJobStarted()
	{
		return OnIndividualJobStartedDelegateNative;
	}

	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	void SetInitializationTime(const FDateTime& InInitializationTime) { CustomInitializationTime = InInitializationTime; }

	/** Should it render without any UI elements showing up (such as the rendering progress window)? */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	void SetIsRenderingOffscreen(const bool bInRenderOffscreen) { bRenderOffscreen = bInRenderOffscreen; }

	/** Will it render without any UI elements showing up (such as the rendering progress window)? */
	UFUNCTION(BlueprintPure, Category = "Movie Render Pipeline")
	bool IsRenderingOffscreen() const { return bRenderOffscreen; }

	/**
	 * Set whether the executor should be allowed to use unsaved levels when rendering (by default, this is not permitted). There are some very
	 * specific circumstances where this may be OK. Do not set this unless you're certain it will not cause issues in your use case.
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	UE_API void SetAllowUsingUnsavedLevels(const bool bShouldAllow);

protected:
	//~ Begin UMoviePipelineLinearExecutorBase interface
	UE_API virtual void Start(const UMoviePipelineExecutorJob* InJob) override;
	UE_API virtual void BeginDestroy() override;
	UE_API virtual void OnExecutorFinishedImpl() override;
	//~ End UMoviePipelineLinearExecutorBase interface

	//~ Begin UMoviePipelineExecutorBase interface
	UE_API virtual bool GetSupportsPostRenderActions_Implementation() override;
	//~ End UMoviePipelineExecutorBase interface
	
	/**
	* This should be called after PIE has been shut down for an individual job and it is generally safer to
	* make modifications to the editor world.
	*/
	UE_API void OnIndividualJobFinishedImpl(FMoviePipelineOutputData InOutputData);
	/**
	* This is called after PIE starts up but before UMoviePIpeline::Initialize() is called.
	*/
	UE_API void OnIndividualJobStartedImpl(UMoviePipelineExecutorJob* InJob);
private:
	/** Called when PIE finishes booting up and it is safe for us to spawn an object into that world. */
	UE_API void OnPIEStartupFinished(bool);

	/** If they're using delayed initialization, this is called each frame to process the countdown until start, also updates Window Title each frame. */
	UE_API void OnTick();

	/** Called before PIE tears down the world during shutdown. Used to detect cancel-via-escape/stop PIE. */
	UE_API void OnPIEEnded(bool);

	/** Called when PIE startup is canceled before OnPIEStartupFinished can run. */
	UE_API void OnPIEStartupCancelled();

	/** Marks teardown of a pre-existing PIE session so its cancellation does not cancel our queued request. */
	UE_API void OnPIEPreEnd(bool);

	/** Fails startup if the editor loses both the queued request and any active PIE session. */
	UE_API void OnPIEStartupWatchdogTick();

	/** Called when the instance of the pipeline in the PIE world has finished. */
	UE_API void OnPIEMoviePipelineFinished(FMoviePipelineOutputData InOutputData);
	UE_API void OnJobShotFinished(FMoviePipelineOutputData InOutputData);

	/** Called a short period of time after OnPIEMoviePipelineFinished to allow Editor the time to fully close PIE before we make a new request. */
	UE_API void DelayedFinishNotification();

	/** Removes the initialization screen once initialization has completed. */
	UE_API void ClearInitializationScreen();

	/** Initializes whichever pipeline type is active for this job. */
	UE_API void InitializeActivePipeline(UMoviePipelineExecutorJob* InJob);

	/** Removes the initialization screen after the pipeline's first engine-system flush and before rendering begins. */
	UE_API void OnEngineSystemsFlushed();

	/** Unbinds delegates used only while waiting for PIE startup. */
	UE_API void UnbindPIEStartupDelegates();

	/** Unbinds every PIE and begin-frame delegate owned by this executor. */
	UE_API void UnbindAllPIEDelegates();

	/** Restores editor timing and validation-log state after PIE exits or fails to start. */
	UE_API void RestoreEditorState();

	/** Cleans up and reports a fatal PIE startup failure. */
	UE_API void FailPIEStartup(const FText& InFailureReason);

	/**
	* Reports a fatal error for the current job and a job-finished event with bSuccess = false, then moves on to the
	* next job on the next tick. Only for jobs that fail before a pipeline exists; editor state must already be restored.
	*/
	UE_API void FailCurrentJob(const FText& InFailureReason);

	/** Requests the play session that renders the job, once the editor is on the preview platform the job renders with. */
	UE_API void StartPlaySession(const UMoviePipelineExecutorJob* InJob);

	/**
	 * Switches the editor to the preview platform the job's graph asks for, or back to the one it had before the queue
	 * when the job asks for none. Returns true if the job waits for the platform's shaders (OnPreviewPlatformReady or
	 * OnPreviewPlatformFailed continues it).
	 */
	UE_API bool BeginPreviewPlatformChange(const UMoviePipelineExecutorJob* InJob);

	UFUNCTION()
	UE_API void OnPreviewPlatformReady(FName PreviewPlatformName);

	UFUNCTION()
	UE_API void OnPreviewPlatformFailed(FName PreviewPlatformName);

	/** Switches the editor back to the preview platform it had before a job of this queue changed it. */
	UE_API void RestorePreviewPlatform();

private:
	bool bRenderOffscreen;
	/** If using delayed initialization, how many frames are left before we call Initialize. Will be -1 if not actively counting down. */
	int32 RemainingInitializationFrames;
	bool bPreviousUseFixedTimeStep;
	double PreviousFixedTimeStepDelta;
	TWeakPtr<SWindow> WeakCustomWindow;

	/** Initialization-screen implementation for the PIE preview window. */
	TUniquePtr<FMoviePipelinePIEInitializationScreen> InitializationScreen;

	/** Whether the next PIE cancellation belongs to a pre-existing session being replaced by our request. */
	bool bIgnoreNextPIEStartupCancel = false;

	/** Begin-frame callback that detects a play-session request lost without a cancellation notification. */
	FDelegateHandle PIEStartupWatchdogHandle;

	TOptional<FDateTime> CustomInitializationTime;
	FMoviePipelineOutputData CachedOutputDataParams;

	/** The result the active pipeline reported when it finished. Graph pipelines don't expose it afterwards. False if it never finished. */
	bool bActivePipelineSucceeded = false;

	/** Whether unsaved levels can be rendered from. */
	bool bAllowUnsavedLevels;

	/** Reasons jobs failed validation before PIE started. Shown in one dialog when the queue finishes, unless rendering offscreen. */
	TArray<FText> PrePIEFailureReasons;

	/** Output data generated from all jobs in the queue (one entry in the array for each job). May be a mix of graph and preset output data. */
	TArray<FMoviePipelineOutputData> AllJobOutputData;

	/** The resolved output directories for all jobs that have been rendered. */
	TArray<FString> ResolvedOutputDirectories;

	/** Deprecated. use OnIndividualJobWorkFinishedDelegate instead. */
	UE_DEPRECATED(4.27, "Use OnIndividualJobWorkFinishedDelegate instead.")
	UPROPERTY(BlueprintAssignable, Category = "Movie Render Pipeline")
	FOnMoviePipelineIndividualJobFinished OnIndividualJobFinishedDelegate;

	FOnMoviePipelineIndividualJobFinishedNative OnIndividualJobFinishedDelegateNative;


	/**
	* Called after each job is finished in the queue. Params struct contains an output of all files written. A job that fails
	* before its pipeline is created (validation or PIE startup failure) still reports this, with bSuccess = false, without
	* ever reporting OnIndividualJobStartedDelegate.
	*/
	UPROPERTY(BlueprintAssignable, Category = "Movie Render Pipeline")
	FMoviePipelineWorkFinished OnIndividualJobWorkFinishedDelegate;

	/** 
	* Called after each shot is finished for a particular render. Params struct contains an output of files written for this shot. 
	* Only called if the UMoviePipeline is set up correctly, requires a flag in the output setting to be set. 
	*/
	UPROPERTY(BlueprintAssignable, Category = "Movie Render Pipeline")
	FMoviePipelineWorkFinished OnIndividualShotWorkFinishedDelegate;

	/**
	* Called right before this job is used to initialize a UMoviePipeline.
	*/
	UPROPERTY(BlueprintAssignable, Category = "Movie Render Pipeline")
	FOnMoviePipelineIndividualJobStarted OnIndividualJobStartedDelegate;

	FMoviePipelineWorkFinishedNative OnIndividualJobWorkFinishedDelegateNative;
	FMoviePipelineWorkFinishedNative OnIndividualShotWorkFinishedDelegateNative;
	FOnMoviePipelineIndividualJobStartedNative OnIndividualJobStartedDelegateNative;

	class FValidationMessageGatherer : public FOutputDevice
	{
	public:

		FValidationMessageGatherer();

		void StartGathering()
		{
			FString PageName = FString("High Quality Media Export: ") + FDateTime::Now().ToString();
			ExecutorLog->NewPage(FText::FromString(PageName));
			GLog->AddOutputDevice(this);
		}

		void StopGathering()
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const class FName& Category) override;

		void OpenLog()
		{
			ExecutorLog->Open();
		}

	private:
		TUniquePtr<FMessageLog> ExecutorLog;
		const static TArray<FString> AllowList;
	};

	FValidationMessageGatherer ValidationMessageGatherer;

	/** The editor's preview platform before a job of this queue switched it. Null while no job has. */
	TUniquePtr<FPreviewPlatformInfo> PreviewPlatformBeforeQueue;

	/** The preview platform change the current job waits for. */
	UPROPERTY(Transient)
	TObjectPtr<USetPreviewPlatformAndWaitForCompletionAction> PreviewPlatformAction;

	/** The job that waits for that change. The queue can still be reordered or edited from script while it waits. */
	TWeakObjectPtr<const UMoviePipelineExecutorJob> PreviewPlatformJob;
};

#undef UE_API
