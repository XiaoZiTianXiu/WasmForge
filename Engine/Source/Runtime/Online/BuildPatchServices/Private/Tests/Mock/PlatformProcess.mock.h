// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreTypes.h"

namespace BuildPatchServices
{
	class FMockPlatformProcess
	{
	public:
		static bool ExecElevatedProcess(const TCHAR* URL, const TCHAR* Params, int32* OutReturnCode)
		{
			*OutReturnCode = 0;
			return true;
		}

		static void SleepNoStats(float Seconds)
		{
		}
	};
}

#endif //WITH_DEV_AUTOMATION_TESTS
