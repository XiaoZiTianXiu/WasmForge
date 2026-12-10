// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IncludePython.h"
#include "PyPtr.h"
#include "CoreMinimal.h"

#if WITH_PYTHON

struct FPythonContentModuleInfo;

namespace PySlate
{
	void InitializeModule();
	void ShutdownModule();

	/** Remove the Slate tick callbacks that Python code belonging to the given content module registered. */
	void TeardownPythonContentModule(const FPythonContentModuleInfo& InContentModule);
}

#endif	// WITH_PYTHON
