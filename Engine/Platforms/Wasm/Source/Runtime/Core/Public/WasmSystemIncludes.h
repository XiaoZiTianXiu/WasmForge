// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Unix/UnixSystemIncludes.h without execinfo.h (no backtrace in Emscripten); SSE headers only with WASM_SSE_EMULATION.

#pragma once

#include "CoreTypes.h"
#include "WasmPlatformCompilerSetup.h"

#include <string.h>
#include <alloca.h>
#include <stdlib.h>
#include <stdio.h>
#include <float.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <sys/time.h>
#include <math.h>
#include <wchar.h>
#include <wctype.h>
#include <errno.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <pwd.h>
#include <fcntl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <utime.h>
#include <signal.h>
#include <sys/utsname.h>
#include <libgen.h>

#if WASM_SSE_EMULATION
// Emscripten's SSE headers (SIMD128) for UE's vector math. WebAssembly has no floating-point control register: _mm_getcsr
// returns the default and _mm_setcsr is missing, so denormal and rounding modes cannot change (FScopedFTZFloatMode is a no-op).
#include <smmintrin.h>
static inline void _mm_setcsr(unsigned int) {}
#ifndef _MM_SET_EXCEPTION_MASK
	#define _MM_SET_EXCEPTION_MASK(Mask) ((void)(Mask))
	#define _MM_SET_EXCEPTION_STATE(State) ((void)(State))
	#define _MM_SET_ROUNDING_MODE(Mode) ((void)(Mode))
	#define _MM_SET_FLUSH_ZERO_MODE(Mode) ((void)(Mode))
#endif
#endif

struct tagRECT
{
	int32 left;
	int32 top;
	int32 right;
	int32 bottom;
};
typedef struct tagRECT RECT;
