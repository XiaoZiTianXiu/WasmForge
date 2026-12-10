// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Sensitivity/Data/SensitiveDataRecords.h"
#include "Sensitivity/Data/SensitiveRecordUrls.h"
#include "Sensitivity/Errors/SensitiveDataStoreError.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance::Sensitivity
{
/**
 * Stores records that become permanent only on Commit. Created by ISensitiveDataWriter::CreateStoreTransaction.
 *
 * Store may be called more than once; nothing may be called after Commit or Cancel. Records not yet committed may not be
 * readable. If the editor exits without Commit or Cancel (e.g. a crash), cleaning up is the backend's job, e.g. with a
 * time-to-live on uncommitted records. Futures are fulfilled without the game thread.
 *
 * Destroying it unfinished cancels it, without waiting and only logging a failure. It is unfinished until a Commit
 * succeeded or Cancel was called: a failed Commit leaves it unfinished.
 */
class ISensitiveDataStoreTransaction
{
public:

	/** Same contract as ISensitiveDataWriter::Store. */
	virtual TFuture<TValueOrError<FSensitiveRecordUrls, FSensitiveDataStoreError>> Store(FSensitiveDataRecords InData) = 0;

	/** Makes everything stored so far permanent. */
	virtual TFuture<TValueOrError<void, FSensitiveDataStoreError>> Commit() = 0;

	/** Removes everything stored so far from the backend. */
	virtual TFuture<TValueOrError<void, FSensitiveDataStoreError>> Cancel() = 0;

	/** @return Whether Cancel and destroying it unfinished remove what was stored. False if records are kept as soon as they are stored. */
	virtual bool CanCancel() const = 0;

	virtual ~ISensitiveDataStoreTransaction() = default;
};
}
