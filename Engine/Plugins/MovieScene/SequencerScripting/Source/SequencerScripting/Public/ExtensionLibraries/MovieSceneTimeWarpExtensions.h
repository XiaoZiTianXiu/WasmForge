// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Variants/MovieSceneTimeWarpVariant.h"
#include "MovieSceneTimeWarpExtensions.generated.h"

class UMovieSceneSection;
class UMovieSceneTimeWarpGetter;

#define UE_API SEQUENCERSCRIPTING_API

/**
 * Function library containing methods that relate to time-warp within Sequencer
 */
UCLASS()
class UMovieSceneTimeWarpExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Converts a timewarp variant struct to a constant play rate
	 */
	UFUNCTION(BlueprintPure, meta=(DisplayName = "To PlayRate", BlueprintAutocast), Category="Sequencer|TimeWarp")
	static UE_API double Conv_TimeWarpVariantToPlayRate(const FMovieSceneTimeWarpVariant& TimeWarp);

	/**
	 * Converts a constant playrate to a timewarp variant
	 */
	UFUNCTION(BlueprintPure, meta=(DisplayName = "To TimeWarp", BlueprintAutocast), Category="Sequencer|TimeWarp")
	static UE_API FMovieSceneTimeWarpVariant Conv_PlayRateToTimeWarpVariant(double ConstantPlayRate);

	/**
	 * Retrieve this timewarp's constant play rate. Will throw an error if the timewarp is not a constant play rate.
	 */
	UFUNCTION(BlueprintPure, meta=(ScriptMethod), Category="Sequencer|TimeWarp")
	static UE_API double ToFixedPlayRate(const FMovieSceneTimeWarpVariant& TimeWarp);

	/**
	 * Assign a constant playrate to this timewarp, overwriting any existing timewarp implementation.
	 */
	UFUNCTION(BlueprintPure, meta=(ScriptMethod), Category="Sequencer|TimeWarp")
	static UE_API void SetFixedPlayRate(UPARAM(ref) FMovieSceneTimeWarpVariant& TimeWarp, double FixedPlayRate);

public:

	UFUNCTION(BlueprintPure, Category="Sequencer|TimeWarp")
	static UE_API void BreakTimeWarp(const FMovieSceneTimeWarpVariant& TimeWarp, double& FixedPlayRate);

	UFUNCTION(BlueprintPure, Category="Sequencer|TimeWarp")
	static UE_API FMovieSceneTimeWarpVariant MakeTimeWarp(double FixedPlayRate);

public:

	/**
	 * List the custom time warp classes that SetCustomTimeWarp accepts, such as the play rate curve and the time warp curve.
	 * In the editor this includes Blueprint time warps that are not loaded yet, and loads them.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<TSubclassOf<UMovieSceneTimeWarpGetter>> GetTimeWarpClasses();

	/** Get the kind of time warp a section uses. Raises for a section without a time warp. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API EMovieSceneTimeWarpType GetTimeWarpType(UMovieSceneSection* Section);

	/** Get the class of a section's custom time warp, or None when the section does not use one. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TSubclassOf<UMovieSceneTimeWarpGetter> GetCustomTimeWarpClass(UMovieSceneSection* Section);

	/**
	 * Replace a section's time warp with a new custom time warp of TimeWarpClass, initialized the way the editor does.
	 * Its curve then appears among the section's channels ("PlayRate" for a play rate curve, "TimeWarp" for a time warp curve).
	 * PlayRate values are play rate multipliers. TimeWarp values are warped times in tick resolution frames, keyed against
	 * unwarped time measured from the section start, so the initial keys map 0 to 0 and the section length to itself.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetCustomTimeWarp(UMovieSceneSection* Section, TSubclassOf<UMovieSceneTimeWarpGetter> TimeWarpClass);

	/**
	 * Get a section's fixed play rate. Returns 0 for a section held on a fixed time.
	 * Raises when the section uses another kind of time warp.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API double GetSectionPlayRate(UMovieSceneSection* Section);

	/**
	 * Give a section a fixed play rate, replacing any custom time warp.
	 * A rate of 0 holds the section on its first frame; GetTimeWarpType then returns FixedTime.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetSectionPlayRate(UMovieSceneSection* Section, double PlayRate);
};

#undef UE_API
