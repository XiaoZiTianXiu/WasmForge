// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"
#include "Misc/EngineVersionComparison.h"

// Useful aliases for changes in editor APIs.

#if UE_VERSION_NEWER_THAN_OR_EQUAL(5,6,0)

using FSlateCompatVector2f = FVector2f;

using FPerformGraphActionLocation = const FVector2f&;

#else

using FSlateCompatVector2f = FVector2D;

using FPerformGraphActionLocation = const FVector2D;

using FDelegateUserObjectConst = const void*;

#endif  // 5.6.0

