// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneDecorationContainerExtensions.generated.h"

class UMovieSceneDecorationContainerObject;
class UMovieSceneScriptingChannel;
class UMovieSceneSequence;

#define UE_API MOVIESCENEANIMMIXERSCRIPTING_API

/**
 * Function library containing methods that extend UMovieSceneDecorationContainerObject for scripting.
 * Exposes the generic decoration API for discovering, adding, and removing decorations on any container.
 */
UCLASS()
class UMovieSceneDecorationContainerExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	// Get all decoration classes that can be added to this container
	UFUNCTION(BlueprintPure, Category = "Sequencer|Decorations", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UClass*> GetCompatibleDecorations(UMovieSceneDecorationContainerObject* Container);

	// Get all decorations currently on this container
	UFUNCTION(BlueprintPure, Category = "Sequencer|Decorations", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UObject*> GetDecorations(UMovieSceneDecorationContainerObject* Container);

	// Find a decoration of a specific class on this container, or nullptr if not present
	UFUNCTION(BlueprintPure, Category = "Sequencer|Decorations", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API UObject* FindDecoration(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass);

	// Add a decoration by class. Returns the decoration (existing or newly created).
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Decorations", meta=(ScriptMethod))
	static UE_API UObject* AddDecoration(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass);

	/**
	 * Add a decoration and initialize its hosted section when the provider has none. A provider may decline to
	 * create a section, in which case the decoration is still returned and its sections are empty. A provider that
	 * creates a section but does not register it is an error: the call raises, and a decoration it added is removed.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UObject* AddDecorationWithSections(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass);

	// Remove a decoration by class
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Decorations", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void RemoveDecoration(UMovieSceneDecorationContainerObject* Container, TSubclassOf<UObject> DecorationClass);

	/**
	 * Return the sections hosted by a section-provider decoration.
	 *
	 * IMovieSceneSectionProviderDecoration::GetSections is a pure C++ virtual,
	 * not a UFUNCTION, so it's unreachable from Python/Blueprint directly.
	 * This wrapper does the C++-side interface cast + dispatch. Returns an
	 * empty array if the decoration does not implement the interface.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Decorations", meta=(AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneSection*> GetDecorationSections(UObject* Decoration);

	/**
	 * Create a hosted section on a section-provider decoration and register
	 * it on the decoration. Returns the new section, or nullptr if the
	 * decoration does not implement IMovieSceneSectionProviderDecoration or
	 * the implementation rejects creation.
	 *
	 * Decorations like UMovieSceneLayerWeightDecoration and
	 * UMovieSceneAnimationMaskDecoration host their own sections; the
	 * keyable channels (e.g. WeightChannel) live on those sections, not on
	 * the decoration itself. Adding a decoration via AddDecoration does NOT
	 * auto-create the hosted section; call this helper after AddDecoration
	 * if you intend to keyframe the decoration's channels.
	 *
	 * AddDecorationWithSections already creates the first hosted section; after
	 * it, call this only to add another section, such as a second Mask section
	 * on a layer. A decoration that hosts a single section, such as a layer
	 * weight, raises a script error once it has one.
	 *
	 * This mutates: it runs under a scoped transaction (so it lands on the undo
	 * stack), calls Modify() on the decoration (dirtying the owning package),
	 * invalidates the affected channel proxies, and notifies Sequencer if the
	 * mutated sequence is the one currently focused.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Decorations", meta=(AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneSection* CreateAndAddDecorationSection(UObject* Decoration);

	/**
	 * Return the section that hosts this decoration's channels. The same
	 * resolution as used by GetDecorationChannels: the decoration's first
	 * hosted section if it has one, otherwise its outer UMovieSceneSection.
	 *
	 * Implementing IMovieSceneSectionProviderDecoration does not guarantee the
	 * first branch - a provider that currently hosts no section still resolves
	 * to its outer section. A section-level RootMotionSettingsDecoration is
	 * exactly that case.
	 *
	 * Use this to reach EditAnywhere UPROPERTYs on the host section
	 * directly via set_editor_property, rather than going through the
	 * channel proxy. Only properties whose enum or struct type is exposed
	 * to Python convert this way; GapBehavior on a Target's inner section
	 * uses a non-BlueprintType enum and cannot be read or set from Python.
	 * Returns nullptr if no host section can be resolved.
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Decorations", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneSection* GetDecorationHostSection(UObject* Decoration);

	/**
	 * Return scripting-channel wrappers for every channel reachable through
	 * the decoration's host section. Lets Python set/get channel defaults
	 * (including byte-default enum channels via SetDefaultByName) and key
	 * keyable channels via the standard MovieSceneScriptingChannel API,
	 * without a bespoke UFUNCTION per property.
	 *
	 * Host-section resolution: see GetDecorationHostSection.
	 *
	 * Because the returned channels live on the host section's combined
	 * proxy, the array may include channels contributed by other
	 * decorations or by the section itself. Filter by ChannelName.
	 *
	 * AnimMixer-specific byte-default-only channels are contributed through the
	 * SequencerScripting custom-channels callback registered by this module at
	 * startup, so they appear here exactly as they would via
	 * UMovieSceneSectionExtensions::GetAllChannels.
	 *
	 * Filter on the channel NAME, not the outliner's display text - they differ
	 * for most of the RootMotionSettings channels:
	 *     name "Root Mode"        (displayed "Mode")
	 *     name "LoopMode"         (displayed "Loop Mode")
	 *     name "KeepState"        (displayed "Keep Root Motion")
	 *     name "RootMotionSource" (displayed "Source")
	 *     name "Space"            (displayed "Space")
	 *
	 * Returns an empty array if no host section can be resolved, and raises a script
	 * error when that happens. Note this differs from GetDecorationSections, which
	 * treats "no sections" as a normal, non-error result - so avoid calling this one
	 * to probe whether an arbitrary decoration has channels, or an automation harness
	 * will see script errors on a legitimate path.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Decorations", meta=(AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneScriptingChannel*> GetDecorationChannels(UObject* Decoration);
};

#undef UE_API
