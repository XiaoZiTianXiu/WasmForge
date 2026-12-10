// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#ifdef WITH_EDITOR
#include <Misc/DirectHeaderCompiling.h>
#define UE_DIRECT_HEADER_COMPILING_AFTER_OPENCV_HEADERS UE_DIRECT_HEADER_COMPILING(AfterOpenCvHeaders)
#endif

// don't include the functions if doing direct header compiling as they will fail
#if defined(UE_DIRECT_HEADER_COMPILING_AFTER_OPENCV_HEADERS) && UE_DIRECT_HEADER_COMPILING_AFTER_OPENCV_HEADERS
#else

#ifdef OPENCV_HEADERS_GUARD
#undef OPENCV_HEADERS_GUARD
#else
#error Mismatched AfterOpenCVHeaders.h detected.
#endif

// HEADER_UNIT_SKIP - Special include (UE requirement)

#include <calib/Defs.h>

#ifdef WITH_EDITOR
#include "PostOpenCVHeaders.h"
#else
CALIB_POP_MACRO("check")
#endif

#endif
