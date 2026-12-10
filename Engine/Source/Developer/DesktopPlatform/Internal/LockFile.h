// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

#define UE_API DESKTOPPLATFORM_API

struct FLockFile
{
	static UE_API bool TryReadAndClear(const TCHAR* FileName, FString& OutContents);
};

#undef UE_API
