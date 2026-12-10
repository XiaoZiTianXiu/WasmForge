// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PyWrapperStruct.h"

#if WITH_PYTHON

class UScriptStruct;

/**
 * Native Python support for FVariant, whose value is stored serialized and so has no reflected form.
 * The value converts to and from the matching native Python value (bool, int, float, str, bytes, Name, or a wrapped core struct).
 */
namespace UE::Python::Variant
{
	/** @return True if InStruct is FVariant. */
	bool IsVariantType(const UScriptStruct* InStruct);

	/**
	 * Wraps a Python value in a new instance of the Python type InType (which must wrap FVariant).
	 * @return A new reference, or null (without setting an error) if the value has no variant form.
	 */
	FPyWrapperStruct* WrapValue(PyObject* InPyValue, PyTypeObject* InType);

	/** Implements construction, VariantValue(value=None) (the Python name of FVariant) */
	int Init(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds);

	/** Adds the get_value, set_value, get_type and is_empty methods to the Python type wrapping FVariant */
	void AddMethods(PyTypeObject* InPyType);
}

#endif	// WITH_PYTHON
