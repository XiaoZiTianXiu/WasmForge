// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SynchronizedClock.h"
#include "PlayerPlatform.h"

namespace Electra
{

	namespace Platform
	{
		FString GetPlatformID()
		{
		#if PLATFORM_MAC
			return FString(TEXT("Mac"));
		#else
			return FString(TEXT("iOS"));
		#endif
		}
	}


	int64 MEDIAutcTime::CurrentMSec()
	{
		FTimespan localTime(FDateTime::UtcNow().GetTicks());
		return (int64)localTime.GetTotalMilliseconds();
	}

}
