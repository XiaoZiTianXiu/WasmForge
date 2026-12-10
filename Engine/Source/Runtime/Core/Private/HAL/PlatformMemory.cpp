// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/PlatformMemory.h"

static_assert(FPlatformMemory::KernelAddressBit < 64, "Unsupported architecture, please declare which address bit distinguish user space from kernel space for non-x64/ARM64 platforms");