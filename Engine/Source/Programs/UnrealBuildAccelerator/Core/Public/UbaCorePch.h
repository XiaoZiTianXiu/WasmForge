// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if UBA_USE_MIMALLOC
#include <mimalloc.h>
#include <mimalloc-override.h>
#if PLATFORM_LINUX
namespace std { inline void* mi_realloc(void* p, size_t newsize) { return ::mi_realloc(p, newsize); } }
#endif
#endif

#include "UbaPlatform.h"
