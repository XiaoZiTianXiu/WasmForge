// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/NonNullPointer.h"

class FProperty;
class UScriptStruct;
struct FAnimNextParamType;
struct FBindableValueBase;
struct FUAFAssetInstance;

// Helpers for bindables that mirror other properties, such as the variables of an asset that an anim node instances.
// They pick and configure the bindable for a property's type, seed its constant, and write its evaluated value into that property's memory.
namespace UE::UAF::BindableValue
{

#if WITH_EDITORONLY_DATA
/**
 * Returns the bindable struct (FBindableFloat, FBindableEnum etc.) that can bind a value of InType.
 * Returns nullptr when no bindable supports the type, and for classes, arrays of classes and enums with a 64-bit underlying type.
 */
UAF_API const UScriptStruct* FindBindableStructForType(const FAnimNextParamType& InType);

/**
 * Returns the bindable struct (FBindableFloat, FBindableEnum etc.) that can bind a value of InProperty's type.
 * Returns nullptr when no bindable supports the type, and for classes, arrays of classes and enums wider than 32 bits.
 */
UAF_API const UScriptStruct* FindBindableStructForProperty(TNonNullPtr<const FProperty> InProperty);

/**
 * Sets InType's enum, struct, object class or array type on a bindable.
 * Does nothing for other bindables.
 * @param	InOutBindable		The bindable to update, an instance of InBindableStruct.
 * @param	InBindableStruct	The bindable's struct type, as returned by FBindableValueBase::GetBindableStructForType(InType).
 * @param	InType				The type of the value the bindable mirrors.
 * @return true if the bindable's value type changed, which may reset its constant.
 */
UAF_API bool ConfigureBindableForType(FBindableValueBase& InOutBindable, const UScriptStruct* InBindableStruct, const FAnimNextParamType& InType);
#endif

/**
 * Evaluates a bindable against an instance and writes the result into a value of InTargetProperty.
 * InTargetProperty must hold the bindable's value type, and the result is undefined when it does not.
 * See EvaluateBindableToMemory.
 */
using FEvaluateBindableFn = void (*)(const FBindableValueBase& InBindable, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory);

/**
 * Returns the evaluator for bindables of InBindableStruct, or nullptr if InBindableStruct is not a supported bindable type.
 * Code that evaluates the same bindable every frame can look the evaluator up once and call it directly.
 */
UAF_API FEvaluateBindableFn FindBindableEvaluator(const UScriptStruct* InBindableStruct);

/**
 * Evaluates a bindable against InContext and writes the result into a value of InTargetProperty.
 * @param	InBindable			The bindable to evaluate, an instance of InBindableStruct.
 * @param	InBindableStruct	The bindable's struct type.
 * @param	InContext			The instance that bindings resolve against. May be null, in which case the constant is used.
 * @param	InTargetProperty	The property type of the destination. Must hold the bindable's value type, and the result is undefined when it does not.
 * @param	OutTargetMemory		The destination value.
 * @return false if InBindableStruct is not a supported bindable type, in which case nothing is written.
 */
UAF_API bool EvaluateBindableToMemory(const FBindableValueBase& InBindable, const UScriptStruct* InBindableStruct, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory);

#if WITH_EDITOR
/**
 * Sets a bindable's constant from a value of InSourceProperty, e.g. to seed a new bindable with a variable's default.
 * Leaves the constant unchanged when InSourceProperty's type does not match the bindable's value type.
 * @param	InOutBindable		The bindable to update, an instance of InBindableStruct.
 * @param	InBindableStruct	The bindable's struct type, such as a non-null result of FindBindableStructForProperty(InSourceProperty).
 * @param	InSourceProperty	The property type of the source value.
 * @param	InSourceMemory		The source value.
 */
UAF_API void SetBindableConstantFromMemory(FBindableValueBase& InOutBindable, TNonNullPtr<const UScriptStruct> InBindableStruct, TNonNullPtr<const FProperty> InSourceProperty,
	TNonNullPtr<const uint8> InSourceMemory);
#endif

} // namespace UE::UAF::BindableValue
