// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace AutoSaveUtils
{
	/** Get the root directory that we should save auto-saved assets and maps to */
	FString GetAutoSaveDir();
}
