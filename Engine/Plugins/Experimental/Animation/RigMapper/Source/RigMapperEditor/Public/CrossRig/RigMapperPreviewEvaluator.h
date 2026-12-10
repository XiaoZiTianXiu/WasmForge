// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigMapperProcessor.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinition;
class USkeletalMeshComponent;

/** Diagnostics describing what the last preview evaluation did. */
struct FRigMapperPreviewStats
{
	/** Number of curves read from the source component. Recorded for logging only; not shown to the user. */
	int32 SourceCurveCount = 0;

	/** Number of the definition's inputs found among the source curves. */
	int32 MatchedInputCount = 0;

	/** Number of inputs the definition declares. */
	int32 DefinitionInputCount = 0;

	/** Number of output curves written to the target component. */
	int32 WrittenOutputCount = 0;

	/** True when the processor failed, as opposed to succeeding but producing nothing. */
	bool bEvaluationFailed = false;

	/** @return A human-readable explanation of the last evaluation, for display in the preview status line. */
	UE_API FString ToString() const;
};

/**
 * Drives a target rig from a source rig through a RigMapperDefinition, for live preview.
 *
 * Operates on two existing skeletal mesh components: reads the source's evaluated curves, maps them
 * through the definition, and writes the results to the target as preview curve overrides. Owns no
 * scene, actors or viewport.
 *
 * Holds a compiled FRigMapperProcessor. Call Invalidate() after any edit to the definition.
 */
class FRigMapperPreviewEvaluator
{
public:
	/**
	 * Sets the definition to preview and invalidates the compiled processor.
	 *
	 * @param InDefinition Definition to map through. Null clears the evaluator.
	 */
	UE_API void SetDefinition(URigMapperDefinition* InDefinition);

	/** @return The definition currently being previewed, or null. */
	URigMapperDefinition* GetDefinition() const
	{
		return Definition.Get();
	}

	/** Discards the compiled processor so the next evaluation recompiles from the definition. */
	UE_API void Invalidate();

	/** @return True once a definition is set and its processor has compiled successfully. */
	UE_API bool IsReadyToEvaluate() const;

	/**
	 * Maps named source curve values onto named target curve values. Touches no component.
	 *
	 * Inputs with no matching source curve are left unset rather than zeroed.
	 *
	 * @param InSourceCurves    Source curve values, keyed by curve name.
	 * @param OutTargetCurves   Receives the resulting target curve values. Reset on entry.
	 * @return True if the definition evaluated successfully.
	 */
	UE_API bool EvaluatePose(const TMap<FName, float>& InSourceCurves, TMap<FName, float>& OutTargetCurves);

	/**
	 * Reads the source component's evaluated curves, maps them, and applies the results to the target
	 * component's single-node anim instance.
	 *
	 * @param InSourceComponent Component to read curves from.
	 * @param InTargetComponent Component to write preview curve overrides to.
	 * @return True if the mapping ran. Does not indicate that the target visibly moved, which also
	 *         requires the target's anim setup to consume the written curves. See FRigMapperPreviewStats.
	 */
	UE_API bool ApplyToTarget(const USkeletalMeshComponent* InSourceComponent, USkeletalMeshComponent* InTargetComponent);

	/**
	 * As ApplyToTarget, with source curve values supplied directly instead of read from a component.
	 * Used by the preview's injection mode.
	 *
	 * @param InSourceCurves    Source curve values, keyed by curve name.
	 * @param InTargetComponent Component to write preview curve overrides to.
	 * @return True if the mapping ran.
	 */
	UE_API bool ApplyCurvesToTarget(const TMap<FName, float>& InSourceCurves, USkeletalMeshComponent* InTargetComponent);

	/**
	 * Releases every preview curve override this evaluator has written, by driving each to zero.
	 *
	 * @param InTargetComponent Component to clear overrides on.
	 */
	UE_API void ClearTargetOverrides(USkeletalMeshComponent* InTargetComponent);

	/** @return Diagnostics from the most recent ApplyToTarget or EvaluatePose call. */
	const FRigMapperPreviewStats& GetLastStats() const
	{
		return LastStats;
	}

	/** @return Curves written by the most recent evaluation, keyed by curve name. */
	const TMap<FName, float>& GetLastOutputCurves() const
	{
		return LastOutputCurves;
	}

	/** @return Number of curve overrides this evaluator is currently driving on the target. */
	int32 GetAppliedOverrideCount() const
	{
		return AppliedCurveNames.Num();
	}

private:
	/** Builds Processor from Definition if it is not already built. @return Whether it is usable. */
	bool EnsureProcessor();

	TWeakObjectPtr<URigMapperDefinition> Definition;

	FRigMapperProcessor Processor;

	/** Distinguishes "never built" from "built from a null or invalid definition". */
	bool bProcessorBuilt = false;

	/** Input names in the order EvaluatePose packs its value array. Kept stable to preserve the processor's index cache. */
	TArray<FName> CachedInputNames;

	/** Every output name the current definition can produce. */
	TArray<FName> CachedOutputNames;

	FRigMapperPreviewStats LastStats;

	TMap<FName, float> LastOutputCurves;

	/** Curve names currently overridden on the target. Survives an evaluation so the next one can retire what it no longer drives. */
	TSet<FName> AppliedCurveNames;
};

#undef UE_API
