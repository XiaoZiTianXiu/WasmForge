// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogFab, Log, All);

// Compile-time format strings, for messages authored in C++.
#define FAB_LOG(Format, ...)         UE_LOG(LogFab, Display, TEXT(Format), ##__VA_ARGS__)
#define FAB_LOG_WARNING(Format, ...) UE_LOG(LogFab, Warning, TEXT(Format), ##__VA_ARGS__)
#define FAB_LOG_ERROR(Format, ...)   UE_LOG(LogFab, Error,   TEXT(Format), ##__VA_ARGS__)
#define FAB_LOG_VERBOSE(Format, ...) UE_LOG(LogFab, Verbose, TEXT(Format), ##__VA_ARGS__)

// UE_LOGF variants. Same as the above except the format literal is UTF-8 ("...") rather than TCHAR,
// which is the engine's preferred form; use %ls for TCHAR* arguments. Both families require a
// compile-time format literal, so untrusted text must always be passed as an *argument*
// (FAB_LOGF_ERROR("%ls", *WebText)) and never as the format string itself.
#define FAB_LOGF(Format, ...)         UE_LOGF(LogFab, Display, Format, ##__VA_ARGS__)
#define FAB_LOGF_WARNING(Format, ...) UE_LOGF(LogFab, Warning, Format, ##__VA_ARGS__)
#define FAB_LOGF_ERROR(Format, ...)   UE_LOGF(LogFab, Error,   Format, ##__VA_ARGS__)
#define FAB_LOGF_VERBOSE(Format, ...) UE_LOGF(LogFab, Verbose, Format, ##__VA_ARGS__)
