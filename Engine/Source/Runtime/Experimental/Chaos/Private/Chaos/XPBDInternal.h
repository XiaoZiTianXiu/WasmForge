// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "HAL/Platform.h"

namespace Chaos::Softs
{
// Used for controlling damping model for xpbd springs (CVar-based testing only)
enum struct EXPBDSplitDampingMode
{
	SingleLambda = 0,
	InterleavedAfter = 1,
	InterleavedBefore = 2,
	TwoPassAfter = 3,
	TwoPassBefore = 4
};
#if UE_BUILD_SHIPPING
const int32 Chaos_XPBDSpring_SplitDampingMode = (int32)EXPBDSplitDampingMode::TwoPassBefore;
#else
extern int32 Chaos_XPBDSpring_SplitDampingMode;
#endif

}  // End namespace Chaos::Softs
