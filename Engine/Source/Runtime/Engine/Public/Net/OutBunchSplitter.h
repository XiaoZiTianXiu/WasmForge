// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Logging/LogCategory.h"

ENGINE_API DECLARE_LOG_CATEGORY_EXTERN(LogNetPartialBunch, Warning, All);

class FOutBunch;

namespace UE::Net
{

/**
 * Splits an outgoing bunch into partial bunches when it exceeds the maximum allowed single-bunch size.
 * The trace collector is transferred from the input bunch to the first element of the returned array; the input bunch's trace collector is cleared.
 */
struct FOutBunchSplitter
{
public:
	explicit FOutBunchSplitter(int32 InMaxSingleBunchSizeBits)
	: MaxSingleBunchSizeBits(InMaxSingleBunchSizeBits)
	{
	}

	/** 
	 * Splits InBunch into partial bunches if its bit count exceeds the maximum single-bunch size. If splitting isn't required a copy of the InBunch is added to OutBunches.
	 * If a trace collector is present on InBunch it will be moved to the first bunch created.
	 */
	ENGINE_API void Split(FOutBunch* InBunch, TArray<FOutBunch*>& OutBunches);

	/** Returns the total number of bunches that will be produced by a split if a bunch with NumBits as passed to the Split function. */
	ENGINE_API int32 GetNumPartialBunches(int64 NumBits) const;

	/** Returns the total number of bunches that will be produced by a split, 1 if no splitting is needed. */
	ENGINE_API int32 GetNumPartialBunches(const FOutBunch& InBunch) const;

private:
	int32 GetMaxPartialBunchSizeBits() const
	{
		// Partial bunches will have whole number of bytes in them.
		return MaxSingleBunchSizeBits & ~7;
	}

	int32 MaxSingleBunchSizeBits = 0;
};

}
