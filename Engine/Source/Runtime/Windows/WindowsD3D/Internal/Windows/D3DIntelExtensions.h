// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifndef INTEL_EXTENSIONS
#define INTEL_EXTENSIONS 0
#endif

#if INTEL_EXTENSIONS
#include "Windows/WindowsD3D12ThirdParty.h"
#define INTC_IGDEXT_D3D12 1
#include "Microsoft/AllowMicrosoftPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <igdext.h>
THIRD_PARTY_INCLUDES_END
#include "Microsoft/HideMicrosoftPlatformTypes.h"

WINDOWSD3D_API INTCExtensionAppInfo1 GetIntelApplicationInfo();
WINDOWSD3D_API void EnableIntelAppDiscovery(uint32 DeviceId);
#endif
