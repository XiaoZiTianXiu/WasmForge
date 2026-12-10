// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneTrackExtensions.generated.h"

class FText;

class UMovieSceneBlenderSystem;
class UMovieSceneCameraCutTrack;
class UMovieSceneTrack;
class UMovieSceneSection;

#define UE_API SEQUENCERSCRIPTING_API

/**
 * Creates, lists, and removes sections owned by movie scene tracks.
 * Section operations reject invalid inputs and inaccessible assets; transactions are caller-owned.
 */
UCLASS()
class UMovieSceneTrackExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Set this track's display name
	 *
	 * @param Track        The track to use
	 * @param InName The name for this track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly, AICallable, AIAccessMode="Write"))
	static UE_API void SetDisplayName(UMovieSceneTrack* Track, const FText& InName);

	/**
	 * Get this track's display name
	 *
	 * @param Track        The track to use
	 * @return This track's display name
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly, AICallable, AIAccessMode="Read"))
	static UE_API FText GetDisplayName(UMovieSceneTrack* Track);

	/**
	 * Set this track row's display name
	 *
	 * @param Track        The track to use
	 * @param InName The name for this track
	 * @param RowIndex The row index for the track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API void SetTrackRowDisplayName(UMovieSceneTrack* Track, const FText& InName, int32 RowIndex);

	/**
	 * Get this track row's display name
	 *
	 * @param Track        The track to use
	 * @param RowIndex The row index for the track
	 * @return This track's display name
	 * 
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API FText GetTrackRowDisplayName(UMovieSceneTrack* Track, int32 RowIndex);

	/**
	 * Add a new section to this track
	 *
	 * @param Track        The track to use
	 * @return The newly created, track-owned section. Raises a script error if creation fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneSection* AddSection(UMovieSceneTrack* Track);

	/**
	 * Add a new section of SectionClass to this track and return it, as the track's add-section menu does for tracks that
	 * offer more than one section type. SectionClass must be a section type the track supports, which on material tracks
	 * includes the legacy parameter section. A Blueprint section type must be visible in this editor and allowed by its
	 * asset reference filter. Like AddSection, the new section keeps its default range.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneSection* AddSectionOfClass(UMovieSceneTrack* Track, TSubclassOf<UMovieSceneSection> SectionClass);

	/**
	 * Access all this track's sections
	 *
	 * @param Track        The track to use
	 * @return This track's sections in native order, or an empty array when the track has none.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneSection*> GetSections(UMovieSceneTrack* Track);

	/**
	 * Remove the specified section
	 *
	 * @param Track        The track to remove the section from, if present
	 * @param Section      A non-null section owned by Track. Removing an already removed section is a no-op.
	 *                     A section hosted by a decoration under Track, such as one Mask section of an animation
	 *                     mixer layer, is removed the way deleting it in Sequencer does: the decoration keeps its
	 *                     other sections, and removing its only section removes the decoration.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void RemoveSection(UMovieSceneTrack* Track, UMovieSceneSection* Section);

	/**
	 * Get the sorting order for this track
	 *
	 * @param Track        The track to get the sorting order from
	 * @return The sorting order of the requested track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API int32 GetSortingOrder(UMovieSceneTrack* Track);
 
	/**
	 * Set the sorting order for this track
	 *
	 * @param Track        The track to get the sorting order from
	 * @param SortingOrder The sorting order to set
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API void SetSortingOrder(UMovieSceneTrack* Track, int32 SortingOrder);
 
	/**
	 * Get the color tint for this track
	 *
	 * @param Track        The track to get the color tint from
	 * @return The color tint of the requested track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API FColor GetColorTint(UMovieSceneTrack* Track);
 
	/**
	 * Set the color tint for this track
	 *
	 * @param Track        The track to set the color tint for
	 * @param ColorTint The color tint to set
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API void SetColorTint(UMovieSceneTrack* Track, const FColor& ColorTint);

	/**
	 * Get the section to key for this track
	 *
	 * @param Track        The track to get the section to key for
	 * @return The section to key for the requested track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneSection* GetSectionToKey(UMovieSceneTrack* Track);
 
	/**
	 * Set the section to key for this track. When properties for this section are modified externally, 
	 * this section will receive those modifications and act accordingly (add/update keys). This is 
	 * especially useful when there are multiple overlapping sections.
	 *
	 * @param Track        The track to set the section to key for
	 * @param Section      The section to key for this track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API void SetSectionToKey(UMovieSceneTrack* Track, UMovieSceneSection* Section);

	/**
	 * Get whether this track has been deactivated, which is the state saved with the asset. Local mute and solo are not included.
	 *
	 * @param Track        The track to query
	 * @return Whether evaluation of this track is disabled
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API bool IsDeactivated(UMovieSceneTrack* Track);

	/**
	 * Get whether a row of this track has been deactivated, which is the state saved with the asset. Local mute and solo are not included.
	 *
	 * @param Track        The track to query
	 * @param RowIndex     The row index to query
	 * @return Whether this row itself is deactivated. A deactivated track also skips every row, see IsDeactivated. Raises when the row index is above the track's last row
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API bool IsRowDeactivated(UMovieSceneTrack* Track, int32 RowIndex);

	/** Whether overlapping camera cut sections blend between their cameras. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API bool GetCameraCutCanBlend(UMovieSceneCameraCutTrack* Track);

	/** Set whether overlapping camera cut sections blend. Disabling it removes section overlaps and easing, as the editor does. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetCameraCutCanBlend(UMovieSceneCameraCutTrack* Track, bool bCanBlend);

	/** Whether camera cut sections auto-arrange to fill gaps. Stays true on a track with more than one row, where auto-arrange is suspended. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API bool GetCameraCutAutoArrangeSections(UMovieSceneCameraCutTrack* Track);

	/** Set whether camera cut sections auto-arrange. Enabling it on a single-row track closes gaps between sections, as the editor does. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetCameraCutAutoArrangeSections(UMovieSceneCameraCutTrack* Track, bool bAutoArrangeSections);

	/** Get the system that blends the track's overlapping sections. Raises for a track without a choice of blender. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TSubclassOf<UMovieSceneBlenderSystem> GetBlenderSystem(UMovieSceneTrack* Track);

	/** Set the system that blends the track's overlapping sections. Must be one of GetSupportedBlenderSystems. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetBlenderSystem(UMovieSceneTrack* Track, TSubclassOf<UMovieSceneBlenderSystem> BlenderSystem);

	/** List the blender systems the track can use. Raises for a track without a choice of blender. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<TSubclassOf<UMovieSceneBlenderSystem>> GetSupportedBlenderSystems(UMovieSceneTrack* Track);
};

#undef UE_API
