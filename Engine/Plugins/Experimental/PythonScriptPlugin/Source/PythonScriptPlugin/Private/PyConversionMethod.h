// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IncludePython.h"
#include "CoreMinimal.h"

#if WITH_PYTHON

enum class EPyConversionMethod : uint8
{
	/** Copy the value */
	Copy,
	/** Steal the value (or fallback to Copy) */
	Steal,
	/** Reference the value from the given owner (or fallback to Copy) */
	Reference,
};

FORCEINLINE void AssertValidPyConversionOwner(PyObject* InPyOwner, const EPyConversionMethod InMethod)
{
	checkf(InPyOwner || InMethod != EPyConversionMethod::Reference, TEXT("EPyConversionMethod::Reference requires a valid owner object"));
}

#endif	// WITH_PYTHON
