// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Math/VectorRegister.h"

// Platform specific vector intrinsics include.
#if PLATFORM_ENABLE_VECTORINTRINSICS_NEON
#include "Chaos/Vector16Int8Neon.h"
#elif defined(__cplusplus_cli)
#include "Chaos/Vector16Int8FPU.h"
#elif PLATFORM_ENABLE_VECTORINTRINSICS
#include "Chaos/Vector16Int8SSE.h"
#else
#include "Chaos/Vector16Int8FPU.h"
#endif
