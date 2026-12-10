// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

void *alloca(size_t);

#define alloca __builtin_alloca

#ifdef __cplusplus
}
#endif // __cplusplus