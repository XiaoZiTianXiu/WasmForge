// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// symslib //
#pragma once

#define SYMS_API

#ifdef __cplusplus
extern "C" {
#endif

#define SYMS_READ_ONLY
#include "syms/overrides/syms_crt_overrides.h"
#include "syms/syms_inc.h"

#ifdef __cplusplus
}
#endif
