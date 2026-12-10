// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Pre-compiled header includes
#include "CoreMinimal.h"
#include "Logging/LogMacros.h"
#include "CrashReportCoreConfig.h"

#if !CRASH_REPORT_UNATTENDED_ONLY
	#include "StandaloneRenderer.h"
#endif // CRASH_REPORT_UNATTENDED_ONLY

/**
 * Run the crash report client app
 */
void RunCrashReportClient(const TCHAR* Commandline);
