// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#if defined(WEBSOCKETS_MANAGER_PLATFORM_INCLUDE)
	#include WEBSOCKETS_MANAGER_PLATFORM_INCLUDE
	typedef WEBSOCKETS_MANAGER_PLATFORM_CLASS FPlatformWebSocketsManager;
#else
	#error "Web Sockets not implemented on this platform yet"
#endif