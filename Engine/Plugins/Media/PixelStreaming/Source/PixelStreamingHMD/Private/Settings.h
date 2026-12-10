// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"

namespace UE::PixelStreamingHMD::Settings
{
	extern void InitialiseSettings();
	extern void CommandLineParseOption();

	// Begin CVars
	extern TAutoConsoleVariable<bool> CVarPixelStreamingEnableHMD;
	extern TAutoConsoleVariable<bool> CVarPixelStreamingHMDMatchAspectRatio;
	extern TAutoConsoleVariable<bool> CVarPixelStreamingHMDApplyEyePosition;
	extern TAutoConsoleVariable<bool> CVarPixelStreamingHMDApplyEyeRotation;
	extern TAutoConsoleVariable<float> CVarPixelStreamingHMDHFOV;
	extern TAutoConsoleVariable<float> CVarPixelStreamingHMDVFOV;
	extern TAutoConsoleVariable<float> CVarPixelStreamingHMDIPD;
	extern TAutoConsoleVariable<float> CVarPixelStreamingHMDProjectionOffsetX;
	extern TAutoConsoleVariable<float> CVarPixelStreamingHMDProjectionOffsetY;
	// End CVars

} // namespace UE::PixelStreamingHMD::Settings
