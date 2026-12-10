// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/HostServices/ProcessUtils.h"

#include "uLang/Common/Common.h"

#if ULANG_PLATFORM_WINDOWS
ULANG_THIRD_PARTY_INCLUDES_START
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#undef LoadLibrary
ULANG_THIRD_PARTY_INCLUDES_END
#elif ULANG_PLATFORM_MAC
#import <Foundation/Foundation.h>
#elif ULANG_PLATFORM_POSIX
#include <limits.h>
#include <unistd.h>
#include <dlfcn.h>
#endif

namespace uLang
{
bool GetCurrentExecutablePath(CUTF8String& OutFilename)
{
#if ULANG_PLATFORM_WINDOWS
    char Buf[MAX_PATH] = {0};
    const DWORD NumChars = GetModuleFileNameA(NULL, Buf, MAX_PATH);
    if (NumChars == 0)
    {
        return false;
    }
    OutFilename = CUTF8String(Buf);
    return GetLastError() == ERROR_SUCCESS;

#elif ULANG_PLATFORM_MAC
    const NSString* NSMainBundleFilename = [[NSBundle mainBundle] executablePath];
    if (NSMainBundleFilename != nil)
    {
        OutFilename = CUTF8String([NSMainBundleFilename UTF8String]);
        return true;
    }
    else
    {
        return false;
    }

#elif ULANG_PLATFORM_POSIX
    char Buf[PATH_MAX + 1] = {0};
    const ssize_t NumChars = readlink("/proc/self/exe", Buf, PATH_MAX);
    if (NumChars == -1)
    {
        return false;
    }
    OutFilename = CUTF8String(Buf);
    return true;
#else
#error "Unsupported platform for compilation."
#endif
}
}    // namespace uLang
