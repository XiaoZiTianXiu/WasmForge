// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreSystemMetadataProvider.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "IoStorePriorityExpressionEvaluator.h"

namespace UE::IoStore
{

TMap<FName, FIoStorePriorityValue> FIoStoreSystemMetadataProvider::GetSystemContext() const
{
	TMap<FName, FIoStorePriorityValue> Context;

	// Memory metrics
	FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();

	// Available physical memory in MB
	const double AvailableMB = static_cast<double>(MemStats.AvailablePhysical) / (1024.0 * 1024.0);
	Context.Add(TEXT("Memory.AvailableMB"), MakePriorityValueNumber(AvailableMB));

	// Used physical memory in MB
	const double UsedMB = static_cast<double>(MemStats.UsedPhysical) / (1024.0 * 1024.0);
	Context.Add(TEXT("Memory.UsedMB"), MakePriorityValueNumber(UsedMB));

	// Total physical memory in MB
	const double TotalMB = static_cast<double>(MemStats.TotalPhysical) / (1024.0 * 1024.0);
	Context.Add(TEXT("Memory.TotalMB"), MakePriorityValueNumber(TotalMB));

	// Network connection type
	FName ConnectionType = DetectNetworkConnectionType();
	Context.Add(TEXT("Network.ConnectionType"), MakePriorityValueFName(ConnectionType));

	return Context;
}

FName FIoStoreSystemMetadataProvider::DetectNetworkConnectionType() const
{
	// Platform-specific network detection
	// This is a simplified implementation - real implementation would query platform APIs

#if PLATFORM_IOS || PLATFORM_ANDROID
	// Mobile platforms - check if on cellular
	// In a real implementation, would use platform-specific APIs to detect network type
	// For now, return a placeholder value
	return FName(TEXT("Unknown"));
#elif PLATFORM_DESKTOP
	// Desktop platforms - assume wired or WiFi
	// In a real implementation, would query Windows/Mac/Linux network APIs
	return FName(TEXT("Wired"));
#else
	return FName(TEXT("Unknown"));
#endif
}

} // namespace UE::IoStore
