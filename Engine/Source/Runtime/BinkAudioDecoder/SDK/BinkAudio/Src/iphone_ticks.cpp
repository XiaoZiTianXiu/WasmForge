// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "ticks.h"

#include <mach/mach_time.h>
#include <unistd.h>

U64 baue_ticks( void )
{
  return mach_absolute_time();
}
