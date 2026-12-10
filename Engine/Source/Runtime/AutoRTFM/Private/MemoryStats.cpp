// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if (defined(__AUTORTFM) && __AUTORTFM)

#include "MemoryStats.h"
#include "Utils.h"

namespace AutoRTFM
{

std::atomic<size_t> FMemoryStats::BytesAllocated = 0;

#if AUTORTFM_CHECK_FOR_ALLOCATION_UNDERFLOW
void FMemoryStats::FatalErrorBytesAllocatedUnderflow()
{
	AUTORTFM_FATAL("FMemoryStats::BytesAllocated has underflowed");
}
#endif

}  // namespace AutoRTFM

#endif  // defined(__AUTORTFM) && __AUTORTFM
