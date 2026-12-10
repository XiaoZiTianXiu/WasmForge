// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieGraphSequenceDataSource.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameTime.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "MovieGraphEditorDataSource.generated.h"

class ISequencer;
class ULevelSequence;
class UMovieSceneSequence;
class UMovieGraphRenderLayer;
struct FMovieGraphEditorCaptureSession;
struct FMovieSceneSequenceID;

/** Camera and evaluation choices captured before the editor is locked for rendering. */
struct FMovieGraphEditorRenderSettings
{
	/** Sequence to duplicate and evaluate privately. Only its frame rates and range are used when bEvaluateSequence is false. */
	TWeakObjectPtr<ULevelSequence> SourceSequence;

	/** Fixed views to render, one shot per entry for stills. Ignored when bUseFixedCamera is false. */
	TArray<UE::MovieGraph::FMinimalCameraInfo> Cameras;

	/** Shot names parallel to Cameras. Must already be de-duplicated. */
	TArray<FString> CameraNames;

	/** Evaluate SourceSequence in the editor world instead of rendering the scene as it currently stands. */
	bool bEvaluateSequence = false;

	/** Use Cameras rather than the sequence's camera cuts. */
	bool bUseFixedCamera = true;

	/** Render a single output frame per camera, all sampling the scene at StillEvaluationTime. */
	bool bStill = true;

	/** Tick-resolution time the sequence is evaluated at for stills. */
	FFrameTime StillEvaluationTime;
};

/**
 * Evaluates a private sequence hierarchy against the live editor world, without a sequence actor or PIE.
 *
 * This drives an FSequencer rather than the UMovieSceneSequencePlayer / ALevelSequenceActor pair that
 * UMovieGraphSequenceDataSource uses. A sequence player would have to spawn an ALevelSequenceActor into the user's
 * level and would evaluate through the runtime spawn register, so every spawnable would be recreated and every
 * animated property would need its own restore handling. FSequencer gives the capture the editor spawn register
 * (so spawnables the open Sequencer already owns can be borrowed rather than duplicated), global pre-animated state
 * capture and restore, and editor-world binding resolution.
 */
UCLASS()
class UMovieGraphEditorDataSource : public UMovieGraphSequenceDataSource
{
	GENERATED_BODY()

public:
	/** Defined out of line so the forward-declared capture session can be held by a TUniquePtr. */
	UMovieGraphEditorDataSource();
	virtual ~UMovieGraphEditorDataSource() override;

	/** Releases the capture session, restoring the editor, while the game thread is still fully alive. */
	virtual void BeginDestroy() override;

	/** Stores the render settings and source sequence. Must be called before the owning pipeline is initialized, since CacheDataPreJob() consumes them. */
	void Configure(const FMovieGraphEditorRenderSettings& InSettings);

	/** Rejects graph nodes and settings that need a game world, an audio device, or blocking per-shot finalization. */
	static bool ValidateGraph(const UMovieGraphEvaluatedConfig* InConfig, FText& OutError);

	/** Rejects sequence hierarchies that cannot be evaluated privately in the editor world (unsupported custom bindings, cycles, and binding IDs that cannot be remapped). */
	static bool ValidateSequence(ULevelSequence* InSequence, FText& OutError);

	/** Locks the editor in a capture session, parks the user's render layers, and builds CaptureSequence and the Sequencer that evaluates it. */
	virtual void CacheDataPreJob(const FMovieGraphInitConfig& InInitConfig) override;

	/** Finishes the capture if OnCaptureFinished() has not already run, then releases the session. */
	virtual void RestoreCachedDataPostJob() override;

	/** Restores animated and editor state and hands the render layers back. The session outlives this so map loads stay blocked while output is exported. */
	virtual void OnCaptureFinished() override;

	/** ValidateGraph() plus checks on settings that conflict with stills or fixed cameras. */
	virtual bool ValidateEvaluatedConfig(const UMovieGraphEvaluatedConfig* InConfig, FText& OutError) const override;

	/** For stills, replaces the single range shot with one shot per fixed camera. */
	virtual void UpdateShotList() override;

	/** The per-shot hierarchy overrides are no-ops for stills: every still camera samples the same scene at the same time. */
	virtual void CacheHierarchyForShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot) override;
	virtual void RestoreHierarchyForShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot) override;
	virtual void MuteShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot) override;
	virtual void UnmuteShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot) override;
	virtual void ExpandShot(
		const TObjectPtr<UMoviePipelineExecutorShot>& InShot,
		int32 InLeftDeltaFrames,
		int32 InLeftDeltaFramesUserPoV,
		int32 InRightDeltaFrames,
		bool bInPrepass) override;

	/** Rates come from CaptureSequence, which copies them from the source sequence when one is set. */
	virtual FFrameRate GetTickResolution() const override;
	virtual FFrameRate GetDisplayRate() const override;

	/** Evaluates the capture Sequencer at InTime (StillEvaluationTime for stills) and registers the shot's cameras with texture streaming. */
	virtual void SyncDataSourceTime(const FFrameTime& InTime) override;

	/** Only track the play state for audio. The Sequencer is advanced by SyncDataSourceTime(), not by playback. */
	virtual void PlayDataSource() override;
	virtual void PauseDataSource() override;
	virtual void StopDataSource() override;

	/** Forwards to the capture Sequencer's audio recording capability. */
	virtual void SetIsRecordingAudio(bool bInIsRecordingAudio) override;

	/** Requests an error shutdown of the owning pipeline when a sequence camera cannot be resolved, since no frame can be produced without one. */
	virtual TArray<UE::MovieGraph::FMinimalCameraInfo> GetCameraInformation(UMoviePipelineExecutorShot* InShot, bool bIncludeSidecar) const override;

private:
	/**
	 * Resolves the shot's render cameras. Returns false, with the index of the camera that could not be resolved, when a
	 * camera's binding resolves to nothing.
	 */
	bool ResolveCameraInformation(UMoviePipelineExecutorShot* InShot, bool bIncludeSidecar, TArray<UE::MovieGraph::FMinimalCameraInfo>& OutCameras, int32& OutMissingCameraIndex) const;

	/** Tells the streaming manager where the shot's render cameras are, so it streams textures for them for the next frame. */
	void AddStreamingViews(UMoviePipelineExecutorShot* InShot) const;

	/**
	 * Duplicates InSequence and its subsequences. OutSequenceIDs receives, for each source sequence, the source and duplicate
	 * sequence ID of every subsequence path below it.
	 */
	ULevelSequence* DuplicateSequence(ULevelSequence* InSequence, TMap<UMovieSceneSequence*, TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>>& OutSequenceIDs);

	/** Points binding IDs in the duplicated hierarchy at the duplicates' sequence IDs, which differ from their sources'. */
	void RemapBindingSequenceIDs(const TMap<UMovieSceneSequence*, TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>>& InSequenceIDs);

	/** The user's sequence, from Settings. Never evaluated or modified; only read to build CaptureSequence. */
	UPROPERTY(Transient)
	TObjectPtr<ULevelSequence> SourceSequence;

	/**
	 * Sequence the pipeline and capture Sequencer evaluate: a private duplicate of SourceSequence when bEvaluateSequence
	 * is set, otherwise an empty transient sequence that carries only the source's frame rates and range.
	 */
	UPROPERTY(Transient)
	TObjectPtr<ULevelSequence> CaptureSequence;

	/** Source to duplicate for every Level Sequence in the hierarchy. Reused when a subsequence appears more than once, and walked when remapping binding IDs. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<ULevelSequence>, TObjectPtr<ULevelSequence>> DuplicatedSequences;

	/** Choices supplied by Configure(). */
	FMovieGraphEditorRenderSettings Settings;

	/** Shot the capture Sequencer was last synced to. Bindings for any other shot are unresolved. */
	TWeakObjectPtr<UMoviePipelineExecutorShot> EvaluatedShot;

	/** Time of the last sync, used to tell a backwards jump from continuous playback for audio. */
	FFrameTime LastEvaluatedTime;

	/** Mirrors the time step's play/pause requests, so audio is only evaluated as playing when the sequence would be. */
	bool bIsPlaying = false;

	/** The user's render layers, parked while the render's layers are active and swapped back in OnCaptureFinished(). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMovieGraphRenderLayer>> CachedRenderLayers;

	UPROPERTY(Transient)
	TObjectPtr<UMovieGraphRenderLayer> CachedActiveRenderLayer;

	/** Evaluates CaptureSequence. Null when the scene is rendered as it stands. Suspended except while SyncDataSourceTime() runs. */
	TSharedPtr<ISequencer> CaptureSequencer;

	/** Editor lock held from CacheDataPreJob() until RestoreCachedDataPostJob(). */
	TUniquePtr<FMovieGraphEditorCaptureSession> Session;
};

