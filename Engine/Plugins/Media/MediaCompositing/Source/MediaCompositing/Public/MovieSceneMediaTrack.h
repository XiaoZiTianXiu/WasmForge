// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Guid.h"
#include "MovieSceneNameableTrack.h"
#include "UObject/ObjectMacros.h"
#include "UObject/StrongObjectPtr.h"
#include "Compilation/IMovieSceneTrackTemplateProducer.h"

#include "MovieSceneMediaTrack.generated.h"

#define UE_API MEDIACOMPOSITING_API

class FMovieSceneMediaTrackClockSink;
class UAsyncFunctionResultFloat;
class UMediaPlayer;
class UMediaSource;
class UMovieSceneMediaSection;
struct FMovieSceneObjectBindingID;


/**
 * Implements a movie scene track for media playback.
 */
UCLASS(MinimalAPI)
class UMovieSceneMediaTrack
	: public UMovieSceneNameableTrack
	, public IMovieSceneTrackTemplateProducer
{
public:

	GENERATED_BODY()

	/**
	 * Create and initialize a new instance.
	 *
	 * @param ObjectInitializer The object initializer.
	 */
	UE_API UMovieSceneMediaTrack(const FObjectInitializer& ObjectInitializer);

public:

	/** Adds a new media source to the track. */
	UE_API virtual UMovieSceneSection* AddNewMediaSourceOnRow(UMediaSource& MediaSource, FFrameNumber Time, int32 RowIndex);
	/** Adds a new media source to the track. */
	UE_API virtual UMovieSceneSection* AddNewMediaSourceProxyOnRow(UMediaSource* MediaSource, const FMovieSceneObjectBindingID& ObjectBinding, int32 MediaSourceProxyIndex, FFrameNumber Time, int32 RowIndex);

	/** Adds a new media source on the next available/non-overlapping row. */
	virtual UMovieSceneSection* AddNewMediaSource(UMediaSource& MediaSource, FFrameNumber Time) { return AddNewMediaSourceOnRow(MediaSource, Time, INDEX_NONE); }
	/** Adds a new media source on the next available/non-overlapping row. */
	virtual UMovieSceneSection* AddNewMediaSourceProxy(UMediaSource* MediaSource, const FMovieSceneObjectBindingID& ObjectBinding, int32 MediaSourceProxyIndex, FFrameNumber Time)
	{
		return AddNewMediaSourceProxyOnRow(MediaSource, ObjectBinding, MediaSourceProxyIndex, Time, INDEX_NONE);
	}

	/**
	 * Called from the media clock.
	 */
	UE_API void TickOutput();

#if WITH_EDITOR
	/**
	 * Starts the process to get the duration of the media.
	 * It might take a frame or more.
	 *
	 * @param MediaSource		Media to inspect.
	 * @param Section			Will set this sequencer section to the length of the media. Must be on this track, in a movie scene. Supersedes an earlier request for the same section.
	 * @param Result			If set, completes with the duration in seconds, or with an error if no duration could be set.
	 * @return False if the section is not on this track in a movie scene or the media could not be opened; Result is then left untouched.
	 */
	UE_API bool StartGetDuration(UMediaSource* MediaSource, UMovieSceneSection* Section, UAsyncFunctionResultFloat* Result = nullptr);

	/** Whether the section is on this track and this track is in its movie scene. */
	UE_API bool IsSectionInMovieScene(const UMovieSceneSection& Section) const;
#else  // WITH_EDITOR
	bool StartGetDuration(UMediaSource* MediaSource, UMovieSceneSection* Section, UAsyncFunctionResultFloat* Result = nullptr) { return false; }
#endif // WITH_EDITOR

public:

	//~ UMovieSceneTrack interface

	UE_API virtual void AddSection(UMovieSceneSection& Section) override;
	UE_API virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	UE_API virtual UMovieSceneSection* CreateNewSection() override;
	UE_API virtual FMovieSceneEvalTemplatePtr CreateTemplateForSection(const UMovieSceneSection& InSection) const override;
	UE_API virtual const TArray<UMovieSceneSection*>& GetAllSections() const override;
	UE_API virtual bool HasSection(const UMovieSceneSection& Section) const override;
	UE_API virtual bool IsEmpty() const override;
	UE_API virtual void RemoveSection(UMovieSceneSection& Section) override;
	UE_API virtual void RemoveSectionAt(int32 SectionIndex) override;
	virtual bool SupportsMultipleRows() const override { return true; }


#if WITH_EDITOR

	UE_API virtual void BeginDestroy() override;
	
	UE_API virtual EMovieSceneSectionMovedResult OnSectionMoved(UMovieSceneSection& Section, const FMovieSceneSectionMovedParams& Params);

#endif // WITH_EDITOR

	/**
	 * Force synchronous frame requests *while* manually scrubbing the media track, at the cost of blocking the editor.
	 * This can be valuable for always maintaining alignment of media & CG while working.
	 */
	UPROPERTY(EditAnywhere, Category = "Media Track")
	bool bSynchronousScrubbing = false;

private:
	/** Base function to add a new section. */
	UE_API UMovieSceneMediaSection* AddNewSectionOnRow(FFrameNumber Time, int32 RowIndex);

	/** List of all media sections. */
	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> MediaSections;

#if WITH_EDITORONLY_DATA

	/** A player we are trying to get the duration from, for the corresponding section. */
	struct FPendingDuration
	{
		TStrongObjectPtr<UMediaPlayer> MediaPlayer;
		TWeakObjectPtr<UMovieSceneSection> Section;
		TStrongObjectPtr<UAsyncFunctionResultFloat> Result;
		/** When the duration was first checked, or negative before that. */
		double FirstCheckTimeSeconds = -1.0;
		bool bHasPlayerOpened = false;
		/** Set once done: the duration, or why none was set. */
		double DurationSeconds = 0.0;
		FString Error;
	};

	/** Players we are trying to get durations from, for the corresponding sections. */
	TArray<FPendingDuration> NewSections;
	/** Our media clock sink. */
	TSharedPtr<FMovieSceneMediaTrackClockSink, ESPMode::ThreadSafe> ClockSink;

#endif // WITH_EDITORONLY_DATA

	/**
	 * Updates all our sections so they have correct texture indices
	 * so the proxy can blend all the sections together correctly.
	 */
	UE_API void UpdateSectionTextureIndices();

#if WITH_EDITOR
	/**
	 * Call this after StartGetDuration to try and get the duration of the media.
	 *
	 * @param Pending			Player that is opening the media, and the section to set to the media duration.
	 * @return True if it is done and the player can be removed, with Pending's duration or error set.
	 */
	UE_API bool GetDuration(FPendingDuration& Pending);
#endif // WITH_EDITOR

};

#undef UE_API
