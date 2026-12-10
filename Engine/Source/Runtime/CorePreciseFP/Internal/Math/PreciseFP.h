// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE
{
COREPRECISEFP_API bool PreciseFPEqual(float Lhs, float Rhs);
COREPRECISEFP_API bool PreciseFPEqual(double Lhs, double Rhs);

COREPRECISEFP_API uint32 PreciseFPHash(float);
COREPRECISEFP_API uint32 PreciseFPHash(double);
} // namespace UE