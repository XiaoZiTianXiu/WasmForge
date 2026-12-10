// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Need CoreMinimal to avoid collisions
#include "CoreMinimal.h"

#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#endif

// Metal C++ wrapper
THIRD_PARTY_INCLUDES_START
    #include <Metal/Metal.h>
    #include "MetalInclude.h"
THIRD_PARTY_INCLUDES_END
