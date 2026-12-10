// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeatures.h"

struct FPlatformWriteInfo
{
	// Length of the tracking window in milliseconds.
	uint64 WindowMS = 0;

	// Bytes of write budget remaining in the current tracking window.
	uint64 BytesRemaining = 0;

	// Hard byte limit for the current tracking window (0 if not tracked by this platform).
	uint64 ByteLimit = 0;

	// Write operation budget remaining in the current tracking window (0 if ops not tracked by this platform).
	uint32 OpsRemaining = 0;

	// Hard operation limit for the tracking window (0 if not tracked by this platform).
	uint32 OpsLimit = 0;

	// Recommended sustained write rate in bytes/second to stay within safe operating margins.
	uint64 AdvisedWriteRate = MAX_uint64;

	// Recommended ops rate per minute to avoid hitting the ops limit (0 if ops not tracked).
	uint32 AdvisedOpsRate = 0;

	// Maximum instantaneous write rate in bytes/second before hitting platform write limits (MAX_uint64 if unconstrained).
	uint64 MaxWriteRate = MAX_uint64;

};

class IPlatformWriteMonitorProvider : public IModularFeature
{
public:
	virtual ~IPlatformWriteMonitorProvider() = default;

	virtual FPlatformWriteInfo GetLatestWriteInfo() = 0;

	// for extending PlatformWrite.DebugShow
	virtual void GetDebugLines(TArray<FString>& OutLines) {}


	static FName GetModularFeatureName()
	{
		return FName("PlatformWriteMonitorProvider"); 
	}
};
