// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/AssertionMacros.h"

#define VERSE_UNREACHABLE()                                                           \
	do                                                                                \
	{                                                                                 \
		FDebug::DumpStackTraceToLog(TEXT("VERSE_UNREACHABLE"), ELogVerbosity::Error); \
		while (true)                                                                  \
		{                                                                             \
			PLATFORM_BREAK();                                                         \
		}                                                                             \
	}                                                                                 \
	while (false)
