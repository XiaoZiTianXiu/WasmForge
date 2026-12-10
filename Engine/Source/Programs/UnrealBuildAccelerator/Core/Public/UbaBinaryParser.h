// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if PLATFORM_WINDOWS
#include "UbaWinBinDependencyParser.h"
#elif PLATFORM_LINUX
#include "UbaLinuxBinDependencyParser.h"
#elif PLATFORM_MAC
#include "UbaMacBinDependencyParser.h"
#endif
