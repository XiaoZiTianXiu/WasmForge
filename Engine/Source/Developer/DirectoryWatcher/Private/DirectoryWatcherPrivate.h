// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogDirectoryWatcher, Log, All);

#if PLATFORM_WINDOWS
#include "Windows/DirectoryWatchRequestWindows.h"
#include "Windows/DirectoryWatcherWindows.h"
#elif PLATFORM_MAC
#include "Mac/DirectoryWatchRequestMac.h"
#include "Mac/DirectoryWatcherMac.h"
#elif PLATFORM_LINUX
#include "Linux/DirectoryWatchRequestLinux.h"
#include "Linux/DirectoryWatcherLinux.h"
#else
#pragma message("FDirectoryWatcher is using DirectoryWatcherStub.h on this platform, which does nothing.")
#include "DirectoryWatcherStub.h"
#endif
