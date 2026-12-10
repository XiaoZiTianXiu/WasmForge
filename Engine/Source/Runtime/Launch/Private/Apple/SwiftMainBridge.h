// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

// Bridge functions for communicating from C++ to SwiftMain.swift.
// See LaunchCPPToSwift.h for an example of going the other way, from SwiftMain.swift to C++.

#if PLATFORM_VISIONOS

namespace UE::SwiftMainBridgeNS
{
	void ConfigureImmersiveSpace(int32 InImmersiveStyle, int32 InUpperLimbVisibility);
}

#endif // PLATFORM_VISIONOS
