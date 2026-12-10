// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PyWrapperStruct.h"

#if WITH_PYTHON

class UScriptStruct;

/**
 * Native Python support for FInstancedStruct, which otherwise can't be built from Python
 * (its native make function is a CustomThunk that Python can't call).
 */
namespace UE::Python::InstancedStruct
{
	/**
	 * @return True if InStruct is exactly FInstancedStruct. Wrappers for derived structs use the FInstancedStruct wrapper
	 * as their Python base type, so they inherit its methods.
	 */
	bool IsInstancedStructType(const UScriptStruct* InStruct);

	/**
	 * Wraps a Python value in a new instance of the Python type InType (which must wrap FInstancedStruct).
	 * Accepts any wrapped Unreal struct, or None for an empty instanced struct.
	 * @return A new reference, or null (without setting an error) if the value is not a struct or None.
	 */
	FPyWrapperStruct* WrapValue(PyObject* InPyValue, PyTypeObject* InType);

	/** Implements construction, InstancedStruct(value=None), where value is a struct to copy, or a struct type (a ScriptStruct or a wrapped struct type) to default-construct, as for reset */
	int Init(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds);

	/** Adds the get_value, set_value, get_struct_type, reset and is_valid methods to the Python type wrapping FInstancedStruct */
	void AddMethods(PyTypeObject* InPyType);
}

#endif	// WITH_PYTHON
