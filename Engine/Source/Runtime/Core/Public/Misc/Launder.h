// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if __cplusplus >= 201703L
#include <new> // IWYU pragma: export
#define UE_LAUNDER(x) std::launder(x)
#else
#define UE_LAUNDER(x) (x)
#endif
