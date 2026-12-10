// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <IO/IoStoreOnDemand.h>
#include <IO/IoStoreOnDemandInternals.h>

namespace UE
{

namespace IoStore
{

FOnDemandHttpStats::FOnDemandHttpStats() = default;
FOnDemandHttpStats::~FOnDemandHttpStats() = default;

uint32 FOnDemandHttpStats::GetRecvKiBps() const
{
	return Internal.IsValid() ? Internal->GetRecvKiBps() : 0;
}

void FOnDemandHttpStats::GetRecvKiBps(uint32 (&Out)[SAMPLE_COUNT]) const
{
	if (Internal.IsValid())
	{
		Internal->GetRecvKiBps(Out);
	}
}

uint32 FOnDemandHttpStats::GetTotalRecvKiB() const
{
	return Internal.IsValid() ? Internal->GetTotalRecvKiB() : 0;
}

uint32 FOnDemandHttpStats::GetTimeToFirstByteMs() const
{
	return Internal.IsValid() ? Internal->GetTimeToFirstByteMs() : 0;
}

int32 FOnDemandHttpStats::GetRateLimitKiBPerSecond() const
{
	return Internal.IsValid() ? Internal->GetRateLimitKiBPerSecond() : 0;
}

} // namespace IoStore
} // namespace UE
