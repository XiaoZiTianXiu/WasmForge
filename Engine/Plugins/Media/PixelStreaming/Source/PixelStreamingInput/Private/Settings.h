// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "InputCoreTypes.h"

namespace UE::PixelStreamingInput::Settings
{
	// Begin CVars
	extern TAutoConsoleVariable<bool> CVarPixelStreamingInputAllowConsoleCommands;
	extern TAutoConsoleVariable<FString> CVarPixelStreamingInputKeyFilter;
	extern TArray<FKey> FilteredKeys;
	// End CVars

	extern void InitialiseSettings();
	extern void CommandLineParseOption();
	template <typename T>
	extern void CommandLineParseValue(const TCHAR* Match, TAutoConsoleVariable<T>& CVar);
	extern void CommandLineParseValue(const TCHAR* Match, TAutoConsoleVariable<FString>& CVar, bool bStopOnSeparator = false);
} // namespace UE::PixelStreamingInput::Settings
