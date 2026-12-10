// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PyWrapperStruct.h"
#include "PyUtil.h"

#if WITH_PYTHON

/** Initialize the PyWrapperMath types and add them to the given Python module */
void InitializePyWrapperMath(PyGenUtil::FNativePythonModule& ModuleInfo);

#endif	// WITH_PYTHON
