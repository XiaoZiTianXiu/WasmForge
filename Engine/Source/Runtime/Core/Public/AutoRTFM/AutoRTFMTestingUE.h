// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM/Testing.h"
#include "Templates/Function.h"


namespace AutoRTFM::Testing
{

#if AUTORTFM_ENABLE_TEST_UTILS

// Calls Intercept to modify the autortfm_extern_api before calling
// autortfm_initialize(), so that tests can intercept or customize the extern
// APIs.
AUTORTFM_DISABLE CORE_API void InterceptExternAPIs(TFunction<void(autortfm_extern_api&)> Intercept);

// Installs a crash handler to print the callstack if the process crashes.
// Can only be called once for the process.
// If TimeoutSeconds is non-zero, then the process will terminate after
// TimeoutSeconds and print the callstack, even if it hasn't crashed.
AUTORTFM_DISABLE CORE_API void PrintCallstackOnCrash(uint32 TimeoutSeconds = 0);

#else // ^^^ AUTORTFM_ENABLE_TEST_UTILS ^^^ | vvv !AUTORTFM_ENABLE_TEST_UTILS vvv

inline void InterceptExternAPIs([[maybe_unused]] TFunction<void(autortfm_extern_api&)> Intercept) {}

inline void PrintCallstackOnCrash([[maybe_unused]] uint32 TimeoutSeconds = 0) {}

#endif // ^^^ !AUTORTFM_ENABLE_TEST_UTILS ^^^
}

