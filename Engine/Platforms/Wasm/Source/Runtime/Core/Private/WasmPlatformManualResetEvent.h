// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The generic mutex and condition variable event (no futex syscall in Emscripten).

#pragma once

#include "GenericPlatform/GenericPlatformManualResetEvent.h"

namespace UE { using FPlatformManualResetEvent = UE::HAL::Private::FGenericPlatformManualResetEvent; }
