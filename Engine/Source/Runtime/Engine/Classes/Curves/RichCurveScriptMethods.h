// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Curves/RichCurve.h"
#include "UObject/Object.h"

#include "RichCurveScriptMethods.generated.h"

/**
 * Python methods for FRichCurve.
 *
 * Reflection can't put methods on a struct, so these static functions are hoisted onto FRichCurve for script
 * (ScriptMethod), which makes rich_curve.get_keys() and so on available. They exist only for scripting and are not
 * part of the C++ curve API: each one forwards to the existing FRichCurve functions, adding the checks a script needs
 * so that it cannot leave a curve with unsorted or non-finite keys. For the same reason the Keys property is hidden from script.
 *
 * Methods that change the curve also notify the object that owns it (ScriptMethodNotifyOwner), so the owner is marked
 * dirty and is recorded for undo, as it would be if the curve had been edited as a property.
 * A failed check raises a script error (a Python exception) and leaves the curve unchanged.
 */
UCLASS(MinimalAPI)
class URichCurveScriptMethods : public UObject
{
	GENERATED_BODY()

public:
	/** Gets a copy of the curve's keys, in time order. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod))
	static ENGINE_API TArray<FRichCurveKey> GetKeys(const FRichCurve& Curve);

	/** Evaluates the curve at the given time. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod))
	static ENGINE_API float Evaluate(const FRichCurve& Curve, float Time);

	/**
	 * Replaces all of the curve's keys. The keys may be in any order and are sorted by time.
	 * The tangents of keys in the Auto tangent mode are recomputed. Keys in any other mode keep the tangents they are given.
	 * Raises if any field of a key is not finite, or if two keys have the same time.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static ENGINE_API void SetKeys(UPARAM(ref) FRichCurve& Curve, const TArray<FRichCurveKey>& Keys);

	/**
	 * Adds a key, keeping the keys in time order. The key's tangents are computed, as for any key in the Auto tangent mode;
	 * to give a key tangents, use SetKeys.
	 * Raises if the time or value is not finite, or if a key already has the time.
	 */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static ENGINE_API void AddKey(UPARAM(ref) FRichCurve& Curve, float Time, float Value, ERichCurveInterpMode InterpMode = RCIM_Linear);

	/** Removes the key at the given index of the keys in time order. Raises if the index is out of range. */
	UFUNCTION(meta=(PythonCallable, ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static ENGINE_API void RemoveKey(UPARAM(ref) FRichCurve& Curve, int32 Index);
};
