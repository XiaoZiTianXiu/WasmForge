// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenericPlatform/GenericPlatformAtomics.h"


static_assert(sizeof(FInt128) == 16, "FInt128 size must be 16 bytes.");
static_assert(alignof(FInt128) == 16, "FInt128 alignment must equals 16.");
