// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Curves/SimpleCurve.h"
#include "UObject/Object.h"

#include "SimpleCurveScriptMethods.generated.h"

/**
 * Python methods for FSimpleCurve.
 *
 * See URichCurveScriptMethods, which these mirror. A simple curve has no tangents, and a single interpolation mode for
 * the whole curve rather than one per key, so its keys carry only a time and a value and the mode has its own accessors.
 */
UCLASS(MinimalAPI)
class USimpleCurveScriptMethods : public UObject
{
	GENERATED_BODY()

public:
	/** Gets a copy of the curve's keys, in time order. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod))
	static ENGINE_API TArray<FSimpleCurveKey> GetKeys(const FSimpleCurve& Curve);

	/** Evaluates the curve at the given time. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod))
	static ENGINE_API float Evaluate(const FSimpleCurve& Curve, float Time);

	/**
	 * Replaces all of the curve's keys. The keys may be in any order and are sorted by time.
	 * Raises if any field of a key is not finite, or if two keys have the same time.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static ENGINE_API void SetKeys(UPARAM(ref) FSimpleCurve& Curve, const TArray<FSimpleCurveKey>& Keys);

	/** Adds a key, keeping the keys in time order. Raises if the time or value is not finite, or if a key already has the time. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static ENGINE_API void AddKey(UPARAM(ref) FSimpleCurve& Curve, float Time, float Value);

	/** Removes the key at the given index of the keys in time order. Raises if the index is out of range. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static ENGINE_API void RemoveKey(UPARAM(ref) FSimpleCurve& Curve, int32 Index);

	/** Gets the interpolation mode used between all of the curve's keys. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod))
	static ENGINE_API ERichCurveInterpMode GetInterpMode(const FSimpleCurve& Curve);

	/** Sets the interpolation mode used between all of the curve's keys. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static ENGINE_API void SetInterpMode(UPARAM(ref) FSimpleCurve& Curve, ERichCurveInterpMode Mode);
};
