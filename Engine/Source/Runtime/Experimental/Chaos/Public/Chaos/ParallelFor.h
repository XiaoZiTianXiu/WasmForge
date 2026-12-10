// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Defines.h"

#if !COMPILE_WITHOUT_UNREAL_SUPPORT
#include "Async/ParallelFor.h"
#else
#include <functional>

// TODO(mlentine): Add parallel support
static void ParallelFor(const int32 Size, std::function<void(int32)> PerParticleFunction)
{
	for (int32 i = 0; i < Size; ++i)
	{
		PerParticleFunction(i);
	}
}
#endif
