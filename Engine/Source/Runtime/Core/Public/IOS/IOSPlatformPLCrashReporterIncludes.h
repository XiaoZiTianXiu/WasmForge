// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================================
	IOSPlatformPLCrashReporterIncludes.h: Wrapper for the third party PLCrashReporter includes for IOS
==============================================================================================*/

#pragma once

THIRD_PARTY_INCLUDES_START
#if !PLATFORM_TVOS && !PLATFORM_VISIONOS
#include "PLCrashReporter.h"
#include "PLCrashReport.h"
#include "PLCrashReportTextFormatter.h"
#endif
THIRD_PARTY_INCLUDES_END
