// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "StructUtils/InstancedStruct.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneAnimMixerTargetExtensions.generated.h"

class UAsyncFunctionResultVoid;
class UMovieSceneAnimBusSection;
class UMovieSceneAnimationMixerTrack;

#define UE_API MOVIESCENEANIMMIXERSCRIPTING_API

/** Completes with the bus section a call added, once the editor has ticked and Sequencer shows it. */
UCLASS(MinimalAPI)
class UMovieSceneAnimBusSectionAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Sequencer|AnimMixer")
	TObjectPtr<UMovieSceneAnimBusSection> Value;

	bool SetValue(TObjectPtr<UMovieSceneAnimBusSection> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/**
 * Where an animation mixer track sends its result, and the buses mixer tracks read from.
 *
 * A track's target is an InstancedStruct holding one of MovieSceneAnimInstanceTarget,
 * MovieSceneAnimBlueprintTarget, MovieSceneAnimNextInjectionTarget or MovieSceneAnimBusTarget; an empty
 * InstancedStruct is the Automatic target. A bus target writes the track's pose to a named bus, and a bus section
 * on another mixer track bound to the same object reads it back.
 *
 * Bus changes are checked for dependency cycles across the mixer tracks bound to the track's object: those of a
 * Sequencer showing the track's sequence, including its subsequences, together with the mixer tracks of the
 * track's own binding.
 *
 * The *Async functions change the track straight away and complete once the editor has ticked, so a Sequencer
 * showing the track has caught up by then. Without a running editor UI they complete immediately.
 */
UCLASS()
class UMovieSceneAnimMixerTargetExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/** The track's animation target, or an empty InstancedStruct for the Automatic target. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FInstancedStruct GetMixedAnimationTarget(UMovieSceneAnimationMixerTrack* Track);

	/**
	 * Set the track's animation target, as the track's target menu does. Pass an empty InstancedStruct for the
	 * Automatic target. Fails, leaving the target unchanged, for a struct that is not an animation target, or when a
	 * bus target would make the object's buses form a cycle or have the track read the bus it writes.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* SetMixedAnimationTargetAsync(UMovieSceneAnimationMixerTrack* Track, const FInstancedStruct& Target);

	/** The buses that the mixer tracks bound to the track's object write or read, sorted by name. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<FName> GetBusNames(UMovieSceneAnimationMixerTrack* Track);

	/**
	 * Add a bus section reading BusName to a layer, as the layer's Bus menu does. It spans the whole sequence until
	 * its range is set. LayerIndex identifies an existing layer without a child track, or equals the layer count to
	 * append one. Fails when reading the bus would create a dependency cycle.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneAnimBusSectionAsyncResult* AddBusSectionAsync(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex, FName BusName);

	/**
	 * Make a bus section read BusName, as its Change Bus menu does. Fails, leaving the section unchanged, when that
	 * would create a dependency cycle. Setting the section's BusName property directly skips this check.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* SetBusSectionBusAsync(UMovieSceneAnimBusSection* Section, FName BusName);
};

#undef UE_API
