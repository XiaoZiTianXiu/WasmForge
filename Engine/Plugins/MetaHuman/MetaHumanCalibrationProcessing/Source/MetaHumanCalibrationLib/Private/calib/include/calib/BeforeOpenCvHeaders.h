// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#ifndef OPENCV_HEADERS_GUARD
#define OPENCV_HEADERS_GUARD
#else
#error Nesting BeforeOpenCvHeaders.h is not allowed!
#endif

#include <calib/Defs.h>

#ifdef WITH_EDITOR
#include "PreOpenCVHeaders.h"
#else
CALIB_PUSH_MACRO("check")
#undef check
#endif
