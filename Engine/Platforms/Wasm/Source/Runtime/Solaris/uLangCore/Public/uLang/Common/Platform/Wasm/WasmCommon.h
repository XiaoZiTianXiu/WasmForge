// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <emscripten/console.h>

//------------------------------------------------------------------
// Warnings

#if defined(__clang__)
#define ULANG_SILENCE_SECURITY_WARNING_START     _Pragma("clang diagnostic push")     _Pragma("clang diagnostic ignored \"-Wformat-security\"")
#define ULANG_SILENCE_SECURITY_WARNING_END     _Pragma("clang diagnostic pop")
#endif

//------------------------------------------------------------------
// Debug break (WebAssembly has no breakpoint instruction: trap, as PLATFORM_BREAK does)

#define ULANG_BREAK() __builtin_trap()

namespace uLang
{

//------------------------------------------------------------------
// Check if debugger is present

inline bool IsDebuggerPresent()
{
    return false;
}

//------------------------------------------------------------------
// Send string to debugger output window (the browser console)

inline void LogDebugMessage(const char* Message)
{
    emscripten_console_log(Message);
}

}
