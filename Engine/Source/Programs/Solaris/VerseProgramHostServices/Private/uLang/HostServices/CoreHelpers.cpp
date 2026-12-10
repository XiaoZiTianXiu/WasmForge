// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/HostServices/CoreHelpers.h"
#include "uLang/Common/Text/UTF8String.h"
#include <stdio.h>  // for vsprintf()
#include <stdarg.h> // for va_list, va_start, va_arg, va_end
#include <stdlib.h> // for alloca

namespace uLang
{
EErrorAction DefaultAssertHandler(EAssertSeverity Severity, const char* ExprText, const char* FileText, int32_t Line, const char* Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    CUTF8String Message(Format, Args);
    va_end(Args);

	::fprintf(stderr, "Assertion failed: %s [File:%s] [Line: %i] %s\n", ExprText, FileText, Line, *Message);

    // uLang asserts abort via ULANG_BREAK. Flush any buffered output first.
    ::fflush(stdout);
    ::fflush(stderr);

    return (Severity == EAssertSeverity::Fatal || IsDebuggerPresent())
        ? EErrorAction::Break
        : EErrorAction::Continue;
}

void DefaultLogMessage(ELogVerbosity Verbosity, const char* Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    CUTF8String Message(Format, Args);
    va_end(Args);

    // Print to console
    if (Verbosity <= ELogVerbosity::Display)
    {
        FILE* Out = Verbosity <= ELogVerbosity::Warning ? stderr : stdout;
        ::fprintf(Out, "%s\n", *Message);
    }

    // Also print to debugger output window
    CUTF8String MessageLF("%s\n", *Message);
    LogDebugMessage(*MessageLF);
}

} // namespace uLang
