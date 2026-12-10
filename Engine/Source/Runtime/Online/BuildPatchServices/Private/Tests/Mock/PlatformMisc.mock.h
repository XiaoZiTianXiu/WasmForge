// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace BuildPatchServices
{
	class FMockPlatformMisc
	{
	public:
		static uint32 GetLastError()
		{
			return 0;
		}
	};
}

#endif //WITH_DEV_AUTOMATION_TESTS
