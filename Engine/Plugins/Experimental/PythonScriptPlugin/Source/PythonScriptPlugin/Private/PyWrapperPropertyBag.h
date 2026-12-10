// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PyWrapperStruct.h"

#if WITH_PYTHON

class UScriptStruct;

/**
 * Native Python support for FInstancedPropertyBag, whose operations are otherwise only available from C++: reading and
 * setting the value of a property in place, adding, removing, renaming, reordering and retyping properties, and their metadata.
 * A value that is read is a copy, so it is not left pointing into a bag whose layout has since changed.
 */
namespace UE::Python::PropertyBag
{
	/**
	 * @return True if InStruct is exactly FInstancedPropertyBag. Wrappers for derived structs use the
	 * FInstancedPropertyBag wrapper as their Python base type, so they inherit its methods.
	 */
	bool IsPropertyBagType(const UScriptStruct* InStruct);

	/** Adds the property bag methods to the Python type wrapping FInstancedPropertyBag, which the wrappers of the structs derived from it inherit */
	void AddMethods(PyTypeObject* InPyType);
}

#endif	// WITH_PYTHON
