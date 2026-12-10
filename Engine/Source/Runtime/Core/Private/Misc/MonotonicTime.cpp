// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/MonotonicTime.h"

#include "HAL/PlatformTime.h"

namespace UE
{

FMonotonicTimePoint FMonotonicTimePoint::Now()
{
	return FromSeconds(FPlatformTime::Seconds());
}

} // namespace UE
