// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "MovieSceneTimeUnit.h"
#include "SequencerCurveEditorObject.h"
#include "SequencerSettings.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "LevelSequenceEditorBlueprintLibrary.generated.h"

#define UE_API LEVELSEQUENCEEDITOR_API

struct FMovieSceneBindingProxy;
struct FMovieSceneObjectBindingID;
struct FMovieSceneSequencePlaybackParams;

class ISequencer;
class ULevelSequence;
class UMovieSceneFolder;
class UMovieSceneSection;
class UMovieSceneSubSection;
class UMovieSceneTrack;


UCLASS(MinimalAPI)
class ULevelSequenceEditorBlueprintLibrary : public UBlueprintFunctionLibrary, public IToolsetProvider
{
public:

	GENERATED_BODY()

	/*
	 * Open a level sequence asset
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API bool OpenLevelSequence(ULevelSequence* LevelSequence);

	/*
	 * Get the currently opened root level sequence asset
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API ULevelSequence* GetCurrentLevelSequence();

	/** Create a new Level Sequence asset without allowing an existing asset to be overwritten. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API ULevelSequence* CreateLevelSequence(const FString& PackagePath, const FString& AssetName);

	/*
	 * Get the focused level sequence, which may be a subsequence of the opened root sequence.
	 * Returns nullptr when no Sequencer is open or the focused sequence is not a level sequence.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API ULevelSequence* GetFocusedLevelSequence();

	/*
	 * Focus/view the sequence associated to the given sub sequence section.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void FocusLevelSequence(UMovieSceneSubSection* SubSection);

	/*
	 * Focus/view the parent sequence, popping out of the current sub sequence section.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void FocusParentSequence();

	/*
	 * Get the current sub section hierarchy from the current sequence to the section associated with the focused sequence.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneSubSection*> GetSubSequenceHierarchy();
	
	/*
	 * Close
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void CloseLevelSequence();

	/**
	 * Play the current level sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void Play();

	/**
	 * Pause the current level sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void Pause();

public:

	UE_DEPRECATED(5.4, "Use SetCurrentTime that takes a FMovieSceneSequencePlaybackParams")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (DeprecatedFunction, DeprecationMessage = "Use SetCurrentTime that takes a FMovieSceneSequencePlaybackParams"))
	static UE_API void SetCurrentTime(int32 NewFrame);
	
	UE_DEPRECATED(5.4, "Use GetCurrentTime that returns a FMovieSceneSequencePlaybackParams")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (DeprecatedFunction, DeprecationMessage = "Use GetCurrentTime that returns a FMovieSceneSequencePlaybackParams"))
	static UE_API int32 GetCurrentTime();

	UE_DEPRECATED(5.4, "Use SetCurrentLocalTime that takes a FMovieSceneSequencePlaybackParams")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (DeprecatedFunction, DeprecationMessage = "Use SetCurrentLocalTime that takes a FMovieSceneSequencePlaybackParams"))
	static UE_API void SetCurrentLocalTime(int32 NewFrame);

	UE_DEPRECATED(5.4, "Use GetCurrentLocalTime that takes a FMovieSceneSequencePlaybackParams")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (DeprecatedFunction, DeprecationMessage = "Use GetCurrentLocalTime that returns a FMovieSceneSequencePlaybackParams"))
	static UE_API int32 GetCurrentLocalTime();

	/**
	 * Set global playhead position for the current level sequence. If the requested time is the same as the current time, an evaluation will be forced.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", DisplayName = "Set Current Time")
	static UE_API void SetGlobalPosition(FMovieSceneSequencePlaybackParams PlaybackParams, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Get the current global playhead position
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", DisplayName = "Get Current Time", meta = (AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneSequencePlaybackParams GetGlobalPosition(EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Set local playhead position for the current level sequence. If the requested time is the same as the current time, an evaluation will be forced.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", DisplayName = "Set Current Local Time")
	static UE_API void SetLocalPosition(FMovieSceneSequencePlaybackParams PlaybackParams, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Get the current local playhead position
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", DisplayName = "Get Current Local Time")
	static UE_API FMovieSceneSequencePlaybackParams GetLocalPosition(EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Set playback speed of the current level sequence. Negative speeds play in reverse; zero and non-finite
	 * speeds raise an error and leave the speed unchanged.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SetPlaybackSpeed(float NewPlaybackSpeed);

	/**
	 * Get playback speed of the current level sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API float GetPlaybackSpeed();

	/**
     * Set loop mode (note this is a per user preference)
     */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SetLoopMode(ESequencerLoopMode NewLoopMode);

	/**
	 * Get loop mode (note this is a per user preference)
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API ESequencerLoopMode GetLoopMode();

	/**
	 * Play from the current time to the requested time in frames
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void PlayTo(FMovieSceneSequencePlaybackParams PlaybackParams, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

public:

	/** Return the playback start position */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", DisplayName = "Get Playback Start Time")
	static UE_API FMovieSceneSequencePlaybackParams GetPlaybackStartPosition(EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Return end of the playback range in the Sequencer UI, which accounts for the exclusive upper bound */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", DisplayName = "Get Playback End Time")
	static UE_API FMovieSceneSequencePlaybackParams GetPlaybackEndPosition(EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Check whether the sequence is actively playing. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API bool IsPlaying();

public:

	/** Gets the currently selected tracks, or an empty array when no Sequencer is open. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneTrack*> GetSelectedTracks();

	/** Gets the currently selected sections, or an empty array when no Sequencer is open. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneSection*> GetSelectedSections();

	/** Gets the currently selected channels. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<FSequencerChannelProxy> GetSelectedChannels();

	/** Gets the channel with selected keys. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor")
	static UE_API TArray<FSequencerChannelProxy> GetChannelsWithSelectedKeys();

	/** Gets the selected key indices with this channel */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor")
	static UE_API TArray<int32> GetSelectedKeys(const FSequencerChannelProxy& ChannelProxy);

	/** Gets selected folders, including parent folders of selected tracks or bindings. Returns an empty array when no Sequencer is open. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneFolder*> GetSelectedFolders();

	/** Gets only folders explicitly selected in the outliner. Returns an empty array when no Sequencer is open. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneFolder*> GetDirectlySelectedFolders();

	/** Gets the currently selected object bindings for the focused sequence. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<FMovieSceneBindingProxy> GetSelectedBindings();

	/** Gets the currently selected marked frames, as indices into the focused movie scene's marked frames array. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor")
	static UE_API TArray<int32> GetSelectedMarkedFrames();

	/** Adds tracks from the focused sequence to the selection without clearing it. Raises an error when no Sequencer is open, or without selecting anything when any track is invalid or foreign. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SelectTracks(const TArray<UMovieSceneTrack*>& Tracks);

	/** Adds sections from the focused sequence to the selection without clearing it. Raises an error when no Sequencer is open, or without selecting anything when any section is invalid or foreign. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SelectSections(const TArray<UMovieSceneSection*>& Sections);

	/** Adds channels to the selection without clearing it. A channel name matches a channel of the section or the label of the outliner node that contains it. Raises an error when no Sequencer is open, or without selecting anything when any section is foreign or any name matches nothing. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SelectChannels(const TArray<FSequencerChannelProxy>& Channels);

	/** Select keys from indices */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void SelectKeys(const FSequencerChannelProxy& Channel, const TArray<int32>& Indices);

	/** Adds folders from the focused sequence to the selection without clearing it. Raises an error when no Sequencer is open, or without selecting anything when any folder is invalid or foreign. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SelectFolders(const TArray<UMovieSceneFolder*>& Folders);

	/** Adds bindings of the focused sequence to the selection without clearing it. Raises an error when no Sequencer is open, or without selecting anything when any binding is invalid or foreign. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SelectBindings(const TArray<FMovieSceneBindingProxy>& ObjectBindings);

	/** Deselect bindings */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void DeselectBindings(const TArray<FMovieSceneBindingProxy>& ObjectBindings);

	/** Select marked frames by index into the focused movie scene's marked frames array. Adds to the current marked frame selection. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void SelectMarkedFrames(const TArray<int32>& MarkedFrameIndices);

	/** Deselect marked frames by index into the focused movie scene's marked frames array. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void DeselectMarkedFrames(const TArray<int32>& MarkedFrameIndices);

	/** Empties the current selection. Does nothing when no Sequencer is open. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void EmptySelection();

	/** Empties the marked frame selection, leaving all other selection intact. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void EmptyMarkedFrameSelection();

	/** Empties the key selection, leaving all other selection intact. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void EmptyKeySelection();

	/** Set the selection range start frame. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SetSelectionRangeStart(int32 NewFrame);

	/** Set the selection range end frame. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SetSelectionRangeEnd(int32 NewFrame);

	/** Get the selection range start frame. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API int32 GetSelectionRangeStart();

	/** Get the selection range end frame. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API int32 GetSelectionRangeEnd();

	/** Whether the focused sequence has a selection range. When it does not, the selection range start and end are both 0. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API bool HasSelectionRange();

	/** Clear the focused sequence's selection range as an undoable step, as Clear Selection Range in the time slider does, including on a read-only sequence. Raises when no Sequencer is open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void ClearSelectionRange();

public:

	/** Refresh Sequencer UI on next tick */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void RefreshCurrentLevelSequence();

	/** Force sequencer evaluation and UI update immediately */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void ForceUpdate();

	/**
	 * Restore all pre-animated state captured by the current Sequencer, undoing
	 * transient evaluation side-effects so the affected objects are no longer
	 * referenced by the evaluation. Editor sequences default to KeepState, so
	 * closing them leaves things like AnimMixer AnimNext injections active;
	 * calling this first releases those references (useful before deleting a
	 * sequence, e.g. in automated tests, so ForceDeleteObjects can unload it).
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void RestorePreAnimatedState();

	/** Get the object bound to the given binding ID with the current level sequence editor */
	UFUNCTION(BlueprintPure, Category="Level Sequence Editor")
	static UE_API TArray<UObject*> GetBoundObjects(FMovieSceneObjectBindingID ObjectBinding);

	/** Check whether the current level sequence and its descendants are locked for editing. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API bool IsLevelSequenceLocked();

	/** Sets the lock for the current level sequence and its descendants for editing. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SetLockLevelSequence(bool bLock);

public:

	/** Check whether the lock for the viewport to the camera cuts is enabled. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API bool IsCameraCutLockedToViewport();

	/** Sets the lock for the viewport to the camera cuts. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void SetLockCameraCutToViewport(bool bLock);

public:

	/** Gets whether the specified track filter is on/off */
	UE_DEPRECATED(5.5, "Use IsTrackFilterActive")
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor")
	static UE_API bool IsTrackFilterEnabled(const FText& TrackFilterName);

	/** Checks active state by the filter's localized display name. Unknown names and a closed Sequencer return false. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API bool IsTrackFilterActive(const FText& TrackFilterName);

	/** Sets the specified track filter to be on or off */
	UE_DEPRECATED(5.5, "Use SetTrackFilterActive")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	static UE_API void SetTrackFilterEnabled(const FText& TrackFilterName, bool bEnabled);

	/** Sets the specified track filter to be on or off by display name, ignoring case. Raises an error when no Sequencer is open or no filter has that name. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	static UE_API void SetTrackFilterActive(const FText& TrackFilterName, bool bActive);

	/** Gets available localized filter display names, or an empty array when no Sequencer is open. */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Read"))
	static UE_API TArray<FText> GetTrackFilterNames();

	/** Gets the filter bar's search text. Raises an error when no Sequencer is open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FString GetTrackFilterText();

	/** Sets the filter bar's search text, as typing in the search box does. An empty string clears it. Raises an error when no Sequencer is open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetTrackFilterText(const FString& FilterText);

public:

	/** Get if a custom color for specified channel idendified by it's class and identifier exists */
	UE_DEPRECATED(5.4, "Use USequencerCurveEditorObject::HasCustomColorForChannel")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor",
	meta = (DeprecatedFunction, DeprecationMessage = "Use USequencerCurveEditorObject::HasCustomColorForChannel"))
	static UE_API bool HasCustomColorForChannel(UClass* Class, const FString& Identifier);
	
	/** Get custom color for specified channel idendified by it's class and identifier,if none exists will return white*/
	UE_DEPRECATED(5.4, "Use USequencerCurveEditorObject::GetCustomColorForChannel")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor",
	meta = (DeprecatedFunction, DeprecationMessage = "Use USequencerCurveEditorObject::HasCustomColorForChannel"))
	static UE_API FLinearColor GetCustomColorForChannel(UClass* Class, const FString& Identifier);
	
	/** Set Custom Color for specified channel idendified by it's class and identifier. This will be stored in editor user preferences.*/
	UE_DEPRECATED(5.4, "Use USequencerCurveEditorObject::SetCustomColorForChannel")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor",
	meta = (DeprecatedFunction, DeprecationMessage = "Use USequencerCurveEditorObject::SetCustomColorForChannel"))
	static UE_API void SetCustomColorForChannel(UClass* Class, const FString& Identifier, const FLinearColor& NewColor);
	
	/** Set Custom Color for specified channels idendified by it's class and identifiers. This will be stored in editor user preferences.*/
	UE_DEPRECATED(5.4, "Use USequencerCurveEditorObject::DeleteColorForChannels")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor",
	meta = (DeprecatedFunction, DeprecationMessage = "Use USequencerCurveEditorObject::DeleteColorForChannels"))
	static UE_API void SetCustomColorForChannels(UClass* Class, const TArray<FString>& Identifiers, const TArray<FLinearColor>& NewColors);
	
	/** Set Random Colors for specified channels idendified by it's class and identifiers. This will be stored in editor user preferences.*/
	UE_DEPRECATED(5.4, "Use USequencerCurveEditorObject::SetRandomColorForChannels")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor",
	meta = (DeprecatedFunction, DeprecationMessage = "Use USequencerCurveEditorObject::SetRandomColorForChannels"))
	static UE_API void SetRandomColorForChannels(UClass* Class, const TArray<FString>& Identifiers);
	
	/** Delete for specified channel idendified by it's class and identifier.*/
	UE_DEPRECATED(5.4, "Use USequencerCurveEditorObject::DeleteColorForChannels")
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor",
	meta = (DeprecatedFunction, DeprecationMessage = "Use USequencerCurveEditorObject::DeleteColorForChannels"))
	static UE_API void DeleteColorForChannels(UClass* Class, const FString& Identifier);

public:

	/*
	 * Callbacks
	 */

public:

	/**
	 * Internal function to assign a sequencer singleton.
	 * NOTE: Only to be called by LevelSequenceEditor::Construct.
	 */
	static UE_API void SetSequencer(TSharedRef<ISequencer> InSequencer);

	/**
	 * Return the editor's currently-tracked sequencer, or nullptr if no
	 * level sequence is open. Counterpart to SetSequencer. Used by
	 * scripting modules that need to drive the active ISequencer (e.g.
	 * to evaluate the sequence for bone matching, root-motion baking).
	 *
	 * Not a UFUNCTION because ISequencer is not a Blueprint-exposed type;
	 * intended for native C++ scripting callers.
	 */
	static UE_API TSharedPtr<ISequencer> GetCurrentSequencer();
};

#undef UE_API
