// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "MovieSceneFwd.h"
#include "MovieSceneMarkedFrame.h"
#include "MovieSceneObjectBindingID.h" // for EMovieSceneObjectBindingSpace
#include "MovieSceneTrack.h"
#include "MovieSceneTimeUnit.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "MovieSceneSequenceExtensions.generated.h"

class UMovieScene;
class UMovieSceneFolder;
class UMovieSceneSection;
class UMovieSceneTrack;
enum class EMovieSceneEvaluationType : uint8;
enum class EUpdateClockSource : uint8;
struct FFrameRate;
struct FMovieSceneBindingProxy;
struct FSequencerScriptingRange;
struct FTimecode;
template <typename T> class TSubclassOf;

#define UE_API SEQUENCERSCRIPTING_API

/**
 * Reads and edits sequence tracks, bindings, root folders, frame rates and playback bounds.
 * Playback frames use the sequence display rate with an inclusive start and exclusive end.
 * Timing changes do not wait for pose evaluation. Selected tools obey the owning asset's
 * editor access policy; writes also respect scene read-only state.
 */
UCLASS()
class UMovieSceneSequenceExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()
public:
	/**
	 * Get this sequence's movie scene data
	 *
	 * @param Sequence        The sequence to use
	 * @return This sequence's movie scene data object
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API UMovieScene* GetMovieScene(UMovieSceneSequence* Sequence);

	/**
	 * Check whether this sequence is playable directly outside of a root sub sequence.
	 *
	 * @param Sequence        The sequence to use
	 * @return True if this sequence's cooked data includes everything needed to play it back on its own, false if that data is culled (it can then only play as a sub sequence)
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API bool IsPlayableDirectly(UMovieSceneSequence* Sequence);

	/**
	 * Set whether this sequence is playable directly outside of a root sub sequence.
	 * Disabling this culls the top-level compiled evaluation field in cooked builds to save memory on
	 * complex hierarchies of sequences; the sequence will still evaluate correctly when played as a sub sequence.
	 *
	 * @param Sequence            The sequence to use
	 * @param bPlayableDirectly   Whether the sequence should be playable on its own
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API void SetPlayableDirectly(UMovieSceneSequence* Sequence, bool bPlayableDirectly);

	/**
	 * Get the sequence's root tracks, including its camera-cut track.
	 * Tracks attached to object bindings are not included.
	 *
	 * @param Sequence        The sequence to use
	 * @return An array containing all tracks in this sequence
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneTrack*> GetTracks(UMovieSceneSequence* Sequence);

	/**
	 * Find all tracks of the specified type
	 *
	 * @param Sequence        The sequence to use
	 * @param TrackType     A UMovieSceneTrack class type specifying which types of track to return
	 * @return An array containing any tracks that match the type specified
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeterminesOutputType = "TrackType"))
	static UE_API TArray<UMovieSceneTrack*> FindTracksByType(UMovieSceneSequence* Sequence, TSubclassOf<UMovieSceneTrack> TrackType);

	/**
	 * Find all tracks of the specified type, not allowing sub-classed types
	 *
	 * @param Sequence        The sequence to use
	 * @param TrackType     A UMovieSceneTrack class type specifying the exact types of track to return
	 * @return An array containing any tracks that are exactly the same as the type specified
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, DeterminesOutputType="TrackType"))
	static UE_API TArray<UMovieSceneTrack*> FindTracksByExactType(UMovieSceneSequence* Sequence, TSubclassOf<UMovieSceneTrack> TrackType);

	/**
	 * Add a sequence-level track of the specified concrete type. Camera-cut
	 * tracks occupy the sequence's dedicated camera-cut slot.
	 *
	 * @param Sequence        The sequence to use
	 * @param TrackType     A UMovieSceneTrack class type to create
	 * @return The newly created track, if successful
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeterminesOutputType = "TrackType", AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneTrack* AddTrack(UMovieSceneSequence* Sequence, TSubclassOf<UMovieSceneTrack> TrackType);

	/**
	 * Remove a root or binding track owned by this sequence. Returns false for
	 * a track this sequence does not contain, including a stale camera-cut track.
	 *
	 * @param Sequence        The sequence to use
	 * @param Track           The track to remove
	 * @return Whether the track was successfully removed
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API bool RemoveTrack(UMovieSceneSequence* Sequence, UMovieSceneTrack* Track);

	/**
	 * Gets this sequence's display rate
	 *
	 * @param Sequence        The sequence to use
	 * @return The display rate that this sequence is displayed as
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API FFrameRate GetDisplayRate(UMovieSceneSequence* Sequence);

	/**
	 * Sets this sequence's display rate
	 *
	 * @param Sequence        The sequence to use
	 * @param DisplayRate The display rate that this sequence is displayed as
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetDisplayRate(UMovieSceneSequence* Sequence, FFrameRate DisplayRate);

	/**
	 * Gets this sequence's tick resolution
	 *
	 * @param Sequence        The sequence to use
	 * @return The tick resolution of the sequence, defining the smallest unit of time representable on this sequence
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API FFrameRate GetTickResolution(UMovieSceneSequence* Sequence);

	/**
	 * Sets this sequence's tick resolution and migrates frame times
	 *
	 * @param Sequence        The sequence to use
	 * @param TickResolution The tick resolution of the sequence, defining the smallest unit of time representable on this sequence
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetTickResolution(UMovieSceneSequence* Sequence, FFrameRate TickResolution);

	/**
	 * Sets this sequence's tick resolution directly without migrating frame times
	 *
	 * @param Sequence        The sequence to use
	 * @param TickResolution The tick resolution of the sequence, defining the smallest unit of time representable on this sequence
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API void SetTickResolutionDirectly(UMovieSceneSequence* Sequence, FFrameRate TickResolution);

	/**
	 * Make a new range for this sequence in its display rate
	 *
	 * @param Sequence        The sequence within which to find the binding
	 * @param StartFrame      The frame at which to start the range
	 * @param Duration        The length of the range
	 * @return Specified sequencer range
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API FSequencerScriptingRange MakeRange(UMovieSceneSequence* Sequence, int32 StartFrame, int32 Duration);

	/**
	 * Make a new range for this sequence in seconds
	 *
	 * @param Sequence        The sequence within which to find the binding
	 * @param StartTime       The time in seconds at which to start the range
	 * @param Duration        The length of the range in seconds
	 * @return Specified sequencer range
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API FSequencerScriptingRange MakeRangeSeconds(UMovieSceneSequence* Sequence, float StartTime, float Duration);

	/**
	 * Get playback range of this sequence in display rate resolution
	 *
	 * @param Sequence        The sequence within which to get the playback range
	 * @return Playback range of this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API FSequencerScriptingRange GetPlaybackRange(UMovieSceneSequence* Sequence);

	/**
	 * Get playback start of this sequence in display rate resolution
	 *
	 * @param Sequence        The sequence within which to get the playback start
	 * @return Playback start of this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetPlaybackStart(UMovieSceneSequence* Sequence);

	/**
	 * Get playback start of this sequence in seconds
	 *
	 * @param Sequence        The sequence within which to get the playback start
	 * @return Playback start of this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API float GetPlaybackStartSeconds(UMovieSceneSequence* Sequence);

	/**
	 * Get playback end of this sequence in display rate resolution
	 *
	 * @param Sequence        The sequence within which to get the playback end
	 * @return Playback end of this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetPlaybackEnd(UMovieSceneSequence* Sequence);

	/**
	 * Get playback end of this sequence in seconds
	 *
	 * @param Sequence        The sequence within which to get the playback end
	 * @return Playback end of this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API float GetPlaybackEndSeconds(UMovieSceneSequence* Sequence);

	/**
	 * Set playback start of this sequence
	 *
	 * @param Sequence        The sequence within which to set the playback start
	 * @param StartFrame      The desired start frame for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetPlaybackStart(UMovieSceneSequence* Sequence, int32 StartFrame);

	/**
	 * Set playback start of this sequence in seconds
	 *
	 * @param Sequence        The sequence within which to set the playback start
	 * @param StartTime       The desired start time in seconds for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API void SetPlaybackStartSeconds(UMovieSceneSequence* Sequence, float StartTime);

	/**
	 * Set playback end of this sequence
	 *
	 * @param Sequence        The sequence within which to set the playback end
	 * @param EndFrame        The desired end frame for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetPlaybackEnd(UMovieSceneSequence* Sequence, int32 EndFrame);

	/** Set both playback bounds atomically in display-rate frames. The start is inclusive and the end is exclusive; an equal pair is an empty range. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetPlaybackRange(UMovieSceneSequence* Sequence, int32 StartFrame, int32 EndFrame);

	/**
	 * Set playback end of this sequence in seconds
	 *
	 * @param Sequence        The sequence within which to set the playback end
	 * @param EndTime         The desired end time in seconds for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API void SetPlaybackEndSeconds(UMovieSceneSequence* Sequence, float EndTime);

	/**
	 * Set the sequence view range start in seconds
	 *
	 * @param Sequence The sequence within which to set the view range start
	 * @param StartTimeInSeconds The desired view range start time in seconds for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly))
	static UE_API void SetViewRangeStart(UMovieSceneSequence* InSequence, double StartTimeInSeconds);

	/**
	 * Get the sequence view range start in seconds
	 *
	 * @param Sequence The sequence within which to get the view range start
	 * @return The view range start time in seconds for this sequence
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly, AICallable, AIAccessMode="Read"))
	static UE_API double GetViewRangeStart(UMovieSceneSequence* InSequence);

	/**
	 * Set the sequence view range end in seconds
	 *
	 * @param Sequence The sequence within which to set the view range end
	 * @param StartTimeInSeconds The desired view range end time in seconds for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly))
	static UE_API void SetViewRangeEnd(UMovieSceneSequence* InSequence, double EndTimeInSeconds);

	/**
	 * Get the sequence view range end in seconds
	 *
	 * @param Sequence The sequence within which to get the view range end
	 * @return The view range end time in seconds for this sequence
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly, AICallable, AIAccessMode="Read"))
	static UE_API double GetViewRangeEnd(UMovieSceneSequence* InSequence);

	/**
	 * Set the sequence work range start in seconds
	 *
	 * @param Sequence The sequence within which to set the work range start
	 * @param StartTimeInSeconds The desired work range start time in seconds for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly))
	static UE_API void SetWorkRangeStart(UMovieSceneSequence* InSequence, double StartTimeInSeconds);

	/**
	 * Get the sequence work range start in seconds
	 *
	 * @param Sequence The sequence within which to get the work range start
	 * @return The work range start time in seconds for this sequence
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly, AICallable, AIAccessMode="Read"))
	static UE_API double GetWorkRangeStart(UMovieSceneSequence* InSequence);

	/**
	 * Set the sequence work range end in seconds
	 *
	 * @param Sequence The sequence within which to set the work range end
	 * @param StartTimeInSeconds The desired work range end time in seconds for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly))
	static UE_API void SetWorkRangeEnd(UMovieSceneSequence* InSequence, double EndTimeInSeconds);

	/**
	 * Get the sequence work range end in seconds
	 *
	 * @param Sequence The sequence within which to get the work range end
	 * @return The work range end time in seconds for this sequence
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod, DevelopmentOnly, AICallable, AIAccessMode="Read"))
	static UE_API double GetWorkRangeEnd(UMovieSceneSequence* InSequence);

	/** Set both view range bounds atomically in seconds. Requires finite bounds with start before end. */
	UFUNCTION(meta = (PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetViewRange(UMovieSceneSequence* Sequence, double StartTimeInSeconds, double EndTimeInSeconds);

	/** Set both work range bounds atomically in seconds. Requires finite bounds with start before end. */
	UFUNCTION(meta = (PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetWorkRange(UMovieSceneSequence* Sequence, double StartTimeInSeconds, double EndTimeInSeconds);

	/**
	 * Set the evaluation type for this sequence
	 *
	 * @param Sequence The sequence within which to set the evaluation type
	 * @param InEvaluationType The evaluation type to set for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetEvaluationType(UMovieSceneSequence* InSequence, EMovieSceneEvaluationType InEvaluationType);

	/**
	 * Get the evaluation type for this sequence
	 *
	 * @param Sequence The sequence within which to get the evaluation type
	 * @return The evaluation type for this sequence
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API EMovieSceneEvaluationType GetEvaluationType(UMovieSceneSequence* InSequence);

	/**
	 * Set the clock source for this sequence
	 *
	 * @param Sequence The sequence within which to set the clock source
	 * @param InClockSource The clock source to set for this sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetClockSource(UMovieSceneSequence* InSequence, EUpdateClockSource InClockSource);

	/**
	 * Get the clock source for this sequence
	 *
	 * @param Sequence The sequence within which to get the clock source
	 * @return The clock source for this sequence
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API EUpdateClockSource GetClockSource(UMovieSceneSequence* InSequence);

	/**
	 * Get the custom clock for this sequence
	 * 
	 * @param Sequence The Sequence within which to get the custom clock
	 * @return The MovieSceneClock for this sequence
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API UMovieSceneClock* GetCustomClock(UMovieSceneSequence* InSequence);

	/**
	 * Drive the sequence's playback from ClockSource, as the Custom clock source picker does: an asset or actor that
	 * implements MovieSceneCustomClockSource, or an actor with a component that does. Sets the clock source to Custom.
	 * Raises if the source is hidden in this editor or may not be referenced from this sequence.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetCustomClockSource(UMovieSceneSequence* Sequence, UObject* ClockSource);

	/** Get the actor or asset driving the sequence's custom clock, or None when the sequence does not use one or it is not loaded. Raises if the source is hidden in this editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API UObject* GetCustomClockSource(UMovieSceneSequence* Sequence);

	/**
	 * Find a binding by its exact internal possessable or spawnable name, which
	 * can differ from the binding's display name. Returns an invalid proxy on a
	 * miss; an empty name is an error.
	 *
	 * @param Sequence        The sequence within which to find the binding
	 * @param Name            The internal possessable or spawnable name to match exactly
	 * @return A unique identifier for the binding, or invalid
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneBindingProxy FindBindingByName(UMovieSceneSequence* Sequence, FString Name);

	/**
	 * Attempt to locate a binding in this sequence by its Id
	 *
	 * @param Sequence        The sequence within which to find the binding
	 * @param BindingId       The binding Id to look up
	 * @return A unique identifier for the binding, or invalid
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API FMovieSceneBindingProxy FindBindingById(UMovieSceneSequence* Sequence, FGuid BindingId);

	/**
	 * Get all the bindings in this sequence
	 *
	 * @param Sequence        The sequence to get bindings for
	 * @return An array of unique identifiers for all the bindings in this sequence
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<FMovieSceneBindingProxy> GetBindings(UMovieSceneSequence* Sequence);

	/**
	* Get all the spawnables in this sequence. For Level Sequences, this includes bindings with binding type UMovieSceneSpawnableActorBinding.
	*
	* @param Sequence        The sequence to get spawnables for
	* @return Spawnables in this sequence
	*/
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API TArray<FMovieSceneBindingProxy> GetSpawnables(UMovieSceneSequence* Sequence);

	/**
	* Get all the possessables in this sequence. It is understood for the purpose of this function that this means the bindings are not custom.
	*
	* @param Sequence        The sequence to get possessables for
	* @return Possessables in this sequence
	*/
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API TArray<FMovieSceneBindingProxy> GetPossessables(UMovieSceneSequence* Sequence);

	/**
	 * Add a new binding to this sequence that will possess the specified object
	 *
	 * @param Sequence        The sequence to add a possessable to
	 * @param ObjectToPossess The object that this sequence should possess when evaluating
	 * @return A unique identifier for the new binding
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API FMovieSceneBindingProxy AddPossessable(UMovieSceneSequence* Sequence, UObject* ObjectToPossess);

	/**
	 * Add a binding that resolves to nothing, to be assigned an object later, as Sequencer's New Empty Binding does.
	 * An empty Name gives "EmptyBinding"; either way a number is appended if a binding already has the name.
	 * The binding holds one empty locator, except in sequences without a binding reference table (such as Day Sequences),
	 * where it is a plain possessable with no locator.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API FMovieSceneBindingProxy AddEmptyBinding(UMovieSceneSequence* Sequence, const FString& Name = TEXT(""));

	/**
	 * Add a new binding to this sequence that will spawn the specified object.
	 * For level sequences this will make a custom binding of type UMovieSceneSpawnableActorBinding.
	 *
	 * @param Sequence        The sequence to add to
	 * @param ObjectToSpawn   An object instance to use as a template for spawning
	 * @return A unique identifier for the new binding
	 */
	UE_DEPRECATED(5.5, "AddSpawnableFromInstance is deprecated. Please use AddSpawnableFromInstance in the Level Sequence Editor Subsystem")
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, DeprecatedFunction, DeprecationMessage = "AddSpawnableFromInstance is deprecated. Please use AddSpawnableFromInstance in the Level Sequence Editor Subsystem"))
	static FMovieSceneBindingProxy AddSpawnableFromInstance(UMovieSceneSequence* Sequence, UObject* ObjectToSpawn);

	/**
	 * Add a new binding to this sequence that will spawn the specified object
	 * For level sequences this will make a custom binding of type UMovieSceneSpawnableActorBinding.
	 *
	 * @param Sequence        The sequence to add to
	 * @param ClassToSpawn    A class or blueprint type to spawn for this binding
	 * @return A unique identifier for the new binding
	 */
	UE_DEPRECATED(5.5, "AddSpawnableFromClass is deprecated. Please use AddSpawnableFromClass in the Level Sequence Editor Subsystem")
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, DeprecatedFunction, DeprecationMessage = "AddSpawnableFromClass is deprecated. Please use AddSpawnableFromClass in the Level Sequence Editor Subsystem"))
	static FMovieSceneBindingProxy AddSpawnableFromClass(UMovieSceneSequence* Sequence, UClass* ClassToSpawn);

	/**
	 * Locate all the objects that correspond to the specified object ID, using the specified context
	 *
	 * @param Sequence   The sequence to locate bound objects for
	 * @param InBinding  The object binding
	 * @param Context    Optional context to use to find the required object
	 * @return An array of all bound objects
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod))
	static UE_API TArray<UObject*> LocateBoundObjects(UMovieSceneSequence* Sequence, const FMovieSceneBindingProxy& InBinding, UObject* Context);


	/**
	 * Get the binding ID for a binding within a sequence.
	 * @note: The resulting binding is only valid when applied to properties within the same sequence as this binding. Use GetPortableBindingID for bindings which live in different sub-sequences.
	 *
	 * @param Binding The binding proxy to generate the binding id from
	 * @return The binding's id
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneObjectBindingID GetBindingID(UMovieSceneSequence* Sequence, const FMovieSceneBindingProxy& InBinding);


	/**
	 * Get a portable binding ID for a binding that resides in a different sequence to the one where this binding will be resolved.
	 * @note: This function must be used over GetBindingID when the target binding resides in different shots or sub-sequences.
	 * @note: Only unique instances of sequences within a root sequences are supported
	 *
	 * @param RootSequence The root sequence that contains both the destination sequence (that will resolve the binding ID) and the target sequence that contains the actual binding
	 * @param DestinationSequence The sequence that will own or resolve the resulting binding ID. For example, if the binding ID will be applied to a camera cut section pass the sequence that contains the camera cut track to this parameter.
	 * @param Binding The target binding to create the ID from
	 * @return The binding's id
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneObjectBindingID GetPortableBindingID(UMovieSceneSequence* RootSequence, UMovieSceneSequence* DestinationSequence, const FMovieSceneBindingProxy& InBinding);

	/**
	 * Make a binding for the given binding ID
	 *
	 * @param RootSequence  The root sequence that contains the sequence
	 * @param ObjectBindingID The object binding id that has the guid and the sequence id
	 * @return The new binding proxy
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API FMovieSceneBindingProxy ResolveBindingID(UMovieSceneSequence* RootSequence, FMovieSceneObjectBindingID InObjectBindingID);


	/**
	 * Get the root folders in the provided sequence
	 *
	 * @param Sequence	The sequence to retrieve folders from
	 * @return The folders contained within the given sequence
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneFolder*> GetRootFoldersInSequence(UMovieSceneSequence* Sequence);

	/**
	 * Add a root folder to the given sequence
	 *
	 * @param Sequence			The sequence to add a folder to
	 * @param NewFolderName		The name to give the added folder
	 * @return The newly created folder
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneFolder* AddRootFolderToSequence(UMovieSceneSequence* Sequence, FString NewFolderName);

	/**
	 * Remove a root folder from the given sequence. Will throw an exception if the specified folder is not valid or not a root folder.
	 *
	 * @param Sequence			The sequence That the folder belongs to
	 * @param Folder			The folder to remove
	 */
	UFUNCTION(BlueprintCallable, Category="Sequencer|Sequence", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void RemoveRootFolderFromSequence(UMovieSceneSequence* Sequence, UMovieSceneFolder* Folder);

	/**
	 * Group sections so that moving one moves them all, merging any groups they already belong to.
	 * Requires at least two distinct sections in tracks of this sequence, each with a start or an end frame.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void GroupSections(UMovieSceneSequence* const Sequence, const TArray<UMovieSceneSection*>& Sections);

	/** Remove a section from its group. Raises when the section is not grouped. A group left with one section is dissolved. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void UngroupSection(UMovieSceneSequence* const Sequence, UMovieSceneSection* const Section);

	/**
	 * Return every section grouped with Section, including Section itself, or an empty array when it is not grouped.
	 * A grouped section that has been removed from its track is left out.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneSection*> GetSectionGroup(UMovieSceneSequence* const Sequence, UMovieSceneSection* const Section);

	/** List one section from each section group, the first that a track of the sequence holds. Pass it to GetSectionGroup for the whole group. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneSection*> GetSectionGroups(UMovieSceneSequence* const Sequence);

public:

	/**
	 * Filter the specified array of tracks by class, optionally only matching exact classes
	 *
	 * @param InTracks       The array of tracks to filter
	 * @param DesiredClass   The class to match against
	 * @param bExactMatch    Whether to match sub classes or not
	 * @return A filtered array of tracks
	 */
	static UE_API TArray<UMovieSceneTrack*> FilterTracks(TArrayView<UMovieSceneTrack* const> InTracks, UClass* DesiredClass, bool bExactMatch);

public:

	/*
	 * Get the marks and mark ranges for this sequence
	 *
	 * @param TimeUnit The units for returned frame positions: sequence display rate or tick resolution.
	 * @return Return the user marks and mark ranges
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Get Marks and Mark Ranges", AICallable, AIAccessMode="Read"))
	static UE_API TArray<FMovieSceneMarkedFrame> GetMarkedFramesFromSequence(UMovieSceneSequence* Sequence, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/*
	 * Get the start frame for a mark or mark range
	 *
	 * @param MarkedFrame The mark or mark range to query
	 * @return The start frame for the mark or mark range
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod = "GetStartFrame", DisplayName = "Get Start Frame"))
	static UE_API FFrameNumber GetMarkedFrameStartFrame(const FMovieSceneMarkedFrame& MarkedFrame);

	/*
	 * Get the end frame for a mark or mark range. The end frame is an exclusive bound, so a mark range covers
	 * [StartFrame, EndFrame). A single-frame mark returns its start frame.
	 *
	 * @param MarkedFrame The mark or mark range to query
	 * @return The exclusive end frame for the mark or mark range
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod = "GetEndFrame", DisplayName = "Get End Frame"))
	static UE_API FFrameNumber GetMarkedFrameEndFrame(const FMovieSceneMarkedFrame& MarkedFrame);

	/*
	 * Check if a mark is a mark range or a single-frame mark
	 *
	 * @param MarkedFrame The mark or mark range to query
	 * @return True if it represents a mark range, or false if it is a single-frame mark
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Sequence", meta = (ScriptMethod = "IsRange", DisplayName = "Is Range"))
	static UE_API bool IsMarkedFrameRange(const FMovieSceneMarkedFrame& MarkedFrame);

	/*
	 * Set the comment on a mark or mark range
	 *
	 * @param Sequence The sequence that owns the mark
	 * @param MarkIndex The index of the mark to edit
	 * @param Comment The comment to store on the mark
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API void SetMarkedFrameComment(UMovieSceneSequence* Sequence, int32 MarkIndex, const FString& Comment);

	/*
	 * Set the custom color on a mark or mark range. Setting a color enables the mark's custom-color flag
	 *
	 * @param Sequence The sequence that owns the mark
	 * @param MarkIndex The index of the mark to edit
	 * @param Color The custom color to store on the mark
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API void SetMarkedFrameColor(UMovieSceneSequence* Sequence, int32 MarkIndex, const FLinearColor& Color);

	UE_DEPRECATED(5.4, "GetMarkedFrames is deprecated. Please use GetMarkedFrames that takes a time unit and defaults to display rate instead")
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeprecatedFunction, DeprecationMessage = "GetMarkedFrames is deprecated. Please use GetMarkedFrames that takes a time unit instead"))
	static TArray<FMovieSceneMarkedFrame> GetMarkedFrames(UMovieSceneSequence* Sequence) { return GetMarkedFramesFromSequence(Sequence, EMovieSceneTimeUnit::TickResolution); }

	/*
	 * Add a given user mark or mark range from an already-filled struct, including its label, color,
	 * and determinism fence settings. Determinism fences only take effect on single-frame marks, as
	 * the compiler ignores the fence flag on mark ranges.
	 * A unique label will be generated if the struct's label is empty.
	 * The position comes from the struct's stored range, so this suits structs obtained from
	 * GetMarkedFramesFromSequence or whose Range property was written directly, as Python's
	 * set_editor_property allows. A struct that never carried a range is migrated, placing it at its
	 * deprecated FrameNumber value, so a freshly constructed struct lands at frame 0. Use
	 * AddMarkedFrameRangeToSequence to add a mark at a chosen position.
	 *
	 * @param InMarkedFrame The given user mark or mark range to add
	 * @return The index to the newly added mark or mark range
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Add Mark or Mark Range from Struct"))
	static UE_API int32 AddMarkedFrameToSequence(UMovieSceneSequence* Sequence, const FMovieSceneMarkedFrame& InMarkedFrame, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	UE_DEPRECATED(5.4, "AddMarkedFrame is deprecated. Please use AddMarkedFrame that takes a time unit and defaults to display rate instead")
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeprecatedFunction, DeprecationMessage = "AddMarkedFrame is deprecated. Please use AddMarkedFrame that takes a time unit instead"))
	static int32 AddMarkedFrame(UMovieSceneSequence* Sequence, const FMovieSceneMarkedFrame& InMarkedFrame) { return AddMarkedFrameToSequence(Sequence, InMarkedFrame, EMovieSceneTimeUnit::TickResolution); }

	/*
	 * Adds a mark or mark range at the given start and end frames with default settings (StartFrame == EndFrame
	 * is a single-frame mark, and EndFrame > StartFrame is a mark range) and returns its index in the sorted
	 * array of marks and mark ranges.
	 * A unique label will be generated when the given label is empty.
	 *
	 * @param StartFrame The start frame for the new mark or mark range
	 * @param EndFrame The exclusive end frame for the new mark or mark range - the range covers [StartFrame, EndFrame)
	 *                 (equal to StartFrame for a single-frame mark, and an EndFrame before StartFrame is swapped with it)
	 * @param TimeUnit The units for the start and end frames: sequence display rate or tick resolution.
	 * @param Label The label for the new mark or mark range, or empty to generate a unique one
	 * @return The sorted index of the newly added mark or mark range
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Add Mark or Mark Range from Frames", AICallable, AIAccessMode="Write"))
	static UE_API int32 AddMarkedFrameRangeToSequence(UMovieSceneSequence* Sequence
		, FFrameNumber StartFrame
		, FFrameNumber EndFrame
		, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate
		, const FString& Label = TEXT(""));

	/*
	 * Sets the start and end frames for the given mark or mark range index (StartFrame == EndFrame is a single-frame mark,
	 * and EndFrame > StartFrame is a mark range). Does not maintain sort - call SortMarkedFrames afterwards.
	 *
	 * @param MarkIndex The given user mark or mark range index to edit
	 * @param StartFrame The start frame to set
	 * @param EndFrame The exclusive end frame to set - the range covers [StartFrame, EndFrame)
	 *                 (equal to StartFrame for a single-frame mark, and an EndFrame before StartFrame is swapped with it)
	 * @param TimeUnit The time unit to use for the start and end frames
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Set Mark or Mark Range"))
	static UE_API void SetMarkedFrameRange(UMovieSceneSequence* Sequence
		, int32 MarkIndex
		, FFrameNumber StartFrame
		, FFrameNumber EndFrame
		, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	UE_DEPRECATED(5.9, "SetMarkedFrameInSequence with a single frame number is deprecated. Please use SetMarkedFrameRange that takes a start frame and an end frame.")
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeprecatedFunction, DeprecationMessage = "SetMarkedFrameInSequence with a single frame number is deprecated. Please use SetMarkedFrameRange that takes a start frame and an end frame."))
	static UE_API void SetMarkedFrameInSequence(UMovieSceneSequence* Sequence
		, int32 InMarkIndex
		, FFrameNumber InFrameNumber
		, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	UE_DEPRECATED(5.4, "SetMarkedFrame is deprecated. Please use SetMarkedFrameRange that takes start and end frames and a time unit.")
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeprecatedFunction, DeprecationMessage = "SetMarkedFrame is deprecated. Please use SetMarkedFrameRange that takes start and end frames and a time unit."))
	static void SetMarkedFrame(UMovieSceneSequence* Sequence, int32 InMarkIndex, FFrameNumber InFrameNumber)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		SetMarkedFrameInSequence(Sequence, InMarkIndex, InFrameNumber, EMovieSceneTimeUnit::TickResolution);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	/*
	 * Delete the user mark or mark range by index
	 *
	 * @DeleteIndex The index to the user mark or mark range to delete
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Delete Mark or Mark Range", AICallable, AIAccessMode="Write"))
	static UE_API void DeleteMarkedFrame(UMovieSceneSequence* Sequence, int32 DeleteIndex);

	/*
	 * Delete all user marks and mark ranges
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Delete All Marks and Mark Ranges", AICallable, AIAccessMode="Write"))
	static UE_API void DeleteMarkedFrames(UMovieSceneSequence* Sequence);

	/*
	 * Sort the marks and mark ranges in chronological order
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Sort Marks and Mark Ranges"))
	static UE_API void SortMarkedFrames(UMovieSceneSequence* Sequence);

	/*
	 * Find the user mark or mark range by label
	 *
	 * @InLabel The label to the user mark or mark range to find
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Find Mark or Mark Range By Label", AICallable, AIAccessMode="Read"))
	static UE_API int32 FindMarkedFrameByLabel(UMovieSceneSequence* Sequence, const FString& InLabel);

	/*
	 * Find the user mark or mark range whose start frame matches the given frame number
	 *
	 * @InFrameNumber The frame number to match against each mark's start frame
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Find Mark or Mark Range By Frame Number"))
	static UE_API int32 FindMarkedFrameByFrameNumberInSequence(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	UE_DEPRECATED(5.4, "FindMarkedFrameByFrameNumber is deprecated. Please use FindMarkedFrameByFrameNumber that takes a time unit and defaults to display rate instead")
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeprecatedFunction, DeprecationMessage = "FindMarkedFrameByFrameNumber is deprecated. Please use FindMarkedFrameByFrameNumber that takes a time unit instead"))
	static int32 FindMarkedFrameByFrameNumber(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber) { return FindMarkedFrameByFrameNumberInSequence(Sequence, InFrameNumber, EMovieSceneTimeUnit::TickResolution); }

	/*
	 * Find the single-frame mark whose frame matches the given frame number. Mark ranges are ignored.
	 *
	 * @InFrameNumber The frame number to match against each single-frame mark
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Find Single-Frame Mark By Frame Number"))
	static UE_API int32 FindSingleMarkedFrame(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/*
	 * Find the next/previous user mark or mark range from the given frame number, comparing start frames only
	 *
	 * @InFrameNumber The frame number to find the next/previous user mark or mark range from
	 * @bForward Find forward from the given frame number.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Find Next Mark or Mark Range"))
	static UE_API int32 FindNextMarkedFrameInSequence(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber, bool bForward, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	UE_DEPRECATED(5.4, "FindNextMarkedFrame is deprecated. Please use FindNextMarkedFrame that takes a time unit instead")
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DeprecatedFunction, DeprecationMessage = "FindNextMarkedFrame is deprecated. Please use FindNextMarkedFrame that takes a time unit and defaults to display rate instead"))
	static int32 FindNextMarkedFrame(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber, bool bForward) { return FindNextMarkedFrameInSequence(Sequence, InFrameNumber, bForward, EMovieSceneTimeUnit::TickResolution); }

	/*
	 * Set read only
	 *
	 * @bInReadOnly Whether the movie scene should be read only or not
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API void SetReadOnly(UMovieSceneSequence* Sequence, bool bInReadOnly);

	/*
	 * Is read only
	 *
	 * @return Whether the movie scene is read only or not
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod))
	static UE_API bool IsReadOnly(UMovieSceneSequence* Sequence);

	/*
	 * Set playback range locked
	 *
	 * @bInLocked Whether the movie scene playback range should be locked
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetPlaybackRangeLocked(UMovieSceneSequence* Sequence, bool bInLocked);

	/*
	 * Is playback ranged locked
	 *
	 * @return Whether the movie scene playback range is locked
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API bool IsPlaybackRangeLocked(UMovieSceneSequence* Sequence);

	/** Find the first binding ID stored under a tag, or an invalid ID when absent. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneObjectBindingID FindBindingByTag(UMovieSceneSequence* Sequence, FName TagName);

	/** Copy all binding IDs stored under a tag. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<FMovieSceneObjectBindingID> FindBindingsByTag(UMovieSceneSequence* Sequence, FName TagName);

	/** List the evaluation flags set on the sequence, one entry per flag. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<EMovieSceneSequenceFlags> GetSequenceFlags(UMovieSceneSequence* Sequence);

	/** Set or clear one evaluation flag. Set Volatile on any sequence that will be changed procedurally at runtime. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetSequenceFlag(UMovieSceneSequence* Sequence, EMovieSceneSequenceFlags Flag, bool bEnabled);

	/**
	 * Show or hide the sequence's marks and mark ranges in Sequencer while another sequence in the hierarchy is focused.
	 * An open Sequencer draws the change after LevelSequenceEditorBlueprintLibrary.RefreshCurrentLevelSequence, like other scripted edits.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetMarkedFramesShownGlobally(UMovieSceneSequence* const Sequence, const bool bShow);

	/** Whether the sequence's marks and mark ranges are also drawn in Sequencer while another sequence in the hierarchy is focused */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API bool AreMarkedFramesShownGlobally(UMovieSceneSequence* const Sequence);

	/**
	 * Hide the marks and mark ranges of this sequence and of every sub-sequence beneath it, as Sequencer's Clear Global Marks and Mark Ranges does.
	 * Raises and changes nothing when any sequence in the hierarchy is hidden, or is read-only and still shows its marks.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void ClearMarkedFramesShownGlobally(UMovieSceneSequence* const Sequence);

	/*
	 * Set marks and mark ranges locked
	 *
	 * @bInLocked Whether the movie scene marks and mark ranges should be locked
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Set Marks and Mark Ranges Locked"))
	static UE_API void SetMarkedFramesLocked(UMovieSceneSequence* Sequence, bool bInLocked);

	/*
	 * Are marks and mark ranges locked
	 *
	 * @return Whether the movie scene marks and mark ranges are locked
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Sequence", meta = (ScriptMethod, DisplayName = "Are Marks and Mark Ranges Locked"))
	static UE_API bool AreMarkedFramesLocked(UMovieSceneSequence* Sequence);
};

#undef UE_API
