// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Internationalization/Text.h"
#include "Misc/Timespan.h"
#include "Sensitivity/Errors/SensitiveDataStoreError.h"
#include "Templates/Function.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance::SensitiveStoreWaitUtilsDetail
{
/** @return Whether InWaitFor reported the request done before the project's StorageTimeoutSeconds passed. */
bool WaitWithinTimeout(TFunctionRef<bool(FTimespan)> InWaitFor, const FText& InTaskText);

Sensitivity::FSensitiveDataStoreError MakeTimeoutError();
}

namespace UE::AssetProvenance::SensitiveStoreWaitUtils
{
/**
 * Waits for InFuture on the calling thread, up to the project's StorageTimeoutSeconds, and shows InTaskText if it takes a while.
 * @return What the storage service answered, or Unavailable if it did not answer in time.
 */
template<typename ValueType>
TValueOrError<ValueType, Sensitivity::FSensitiveDataStoreError> WaitForStore(
	TFuture<TValueOrError<ValueType, Sensitivity::FSensitiveDataStoreError>> InFuture, const FText& InTaskText
	)
{
	const bool bAnswered = SensitiveStoreWaitUtilsDetail::WaitWithinTimeout(
		[&InFuture](FTimespan InSlice) { return InFuture.WaitFor(InSlice); }, InTaskText
		);
	if (!bAnswered)
	{
		// The request is abandoned, not cancelled: if it still lands, only the backend's own expiry removes its records.
		return MakeError(SensitiveStoreWaitUtilsDetail::MakeTimeoutError());
	}

	return InFuture.Consume();
}
}
