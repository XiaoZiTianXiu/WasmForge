// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Test-only fault injection. Used by LinuxRuntimeFailures.sh, never linked into UBA.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

void* dlopen(const char* name, int flags)
{
	const char* hidden = getenv("UBA_TEST_MISSING_RUNTIME");
	if (hidden && name && strcmp(hidden, name) == 0) return NULL;
	void* (*next)(const char*, int) = (void* (*)(const char*, int))dlsym(RTLD_NEXT, "dlopen");
	return next ? next(name, flags) : NULL;
}
