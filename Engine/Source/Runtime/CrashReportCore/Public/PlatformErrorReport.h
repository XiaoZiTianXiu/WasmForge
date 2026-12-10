// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if PLATFORM_WINDOWS

#include "Windows/WindowsErrorReport.h"

typedef FWindowsErrorReport FPlatformErrorReport;

#elif PLATFORM_LINUX

#include "Linux/LinuxErrorReport.h"

typedef FLinuxErrorReport FPlatformErrorReport;

#elif PLATFORM_MAC

#include "Mac/MacErrorReport.h"

typedef FMacErrorReport FPlatformErrorReport;

#elif PLATFORM_IOS

#include "IOS/IOSErrorReport.h"

typedef FIOSErrorReport FPlatformErrorReport;

#elif PLATFORM_ANDROID

#include "Android/AndroidErrorReport.h"

typedef FAndroidErrorReport FPlatformErrorReport;

#else

typedef FGenericErrorReport FPlatformErrorReport;

#endif // PLATFORM_LINUX
