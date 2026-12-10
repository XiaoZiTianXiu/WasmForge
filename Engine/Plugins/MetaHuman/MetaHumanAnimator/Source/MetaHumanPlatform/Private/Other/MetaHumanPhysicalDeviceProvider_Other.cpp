// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/Platform.h"

#if !PLATFORM_WINDOWS && !PLATFORM_LINUX && !PLATFORM_MAC

#include "MetaHumanPhysicalDeviceProvider.h"

/**
  * The ability to query hardware GPU devices is only supported on certain platforms.
  * For other platforms we simply return false which generally indicates that
  * a software based fallback should be used.
  *
  * The values within the parameters are not affected.
  * 
  * @param OutUEPhysicalDeviceLUID 
  * @param OutAllPhysicalDeviceLUIDs 
  * @return false
  */
 bool FMetaHumanPhysicalDeviceProvider::GetLUIDs(FString& OutUEPhysicalDeviceLUID, TArray<FString>& OutAllPhysicalDeviceLUIDs)
 {
 	return false;
 }

 int32 FMetaHumanPhysicalDeviceProvider::GetVRAMInMB()
 {
	 return -1;
 }

#endif