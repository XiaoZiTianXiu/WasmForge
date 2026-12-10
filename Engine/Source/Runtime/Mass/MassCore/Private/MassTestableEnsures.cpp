// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Mass/TestableEnsures.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST

DEFINE_LOG_CATEGORY(LogMassTestableEnsures);

namespace UE::Mass::Test
{
	std::atomic<int32> TestsInProgress{0};
}

#endif // !UE_BUILD_SHIPPING && !UE_BUILD_TEST
