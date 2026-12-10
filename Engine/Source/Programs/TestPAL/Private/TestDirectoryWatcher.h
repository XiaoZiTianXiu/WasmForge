// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define USE_DIRECTORY_WATCHER (PLATFORM_WINDOWS || PLATFORM_MAC || PLATFORM_LINUX)

int32 DirectoryWatcherTest(const TCHAR* CommandLine);
