// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Logging/LogMacros.h"

// Log AudioTiming. For verbose detailed timings diagnostics and debugging.
#if UE_BUILD_SHIPPING
// Dial back the compiled verbosity in shipping
ENGINE_API DECLARE_LOG_CATEGORY_EXTERN(LogAudioTiming, Error, Error);
#else // UE_BUILD_SHIPPING
ENGINE_API DECLARE_LOG_CATEGORY_EXTERN(LogAudioTiming, Log, All);
#endif // UE_BUILD_SHIPPING

