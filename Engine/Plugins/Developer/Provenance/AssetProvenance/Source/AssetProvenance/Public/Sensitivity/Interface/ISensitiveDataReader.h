// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Sensitivity/Data/SensitiveDataRecords.h"
#include "Sensitivity/Data/SensitiveRecordUrls.h"
#include "Sensitivity/Errors/SensitiveDataRetrievalError.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance::Sensitivity
{
/**
 * Reads the records a manifest references. Opened by ISensitiveDataStorageService::OpenSensitiveDataReader.
 * Futures are fulfilled without the game thread.
 */
class ISensitiveDataReader
{
public:

	/**
	 * Fails as a whole if any URL cannot be read.
	 * InUrls come from a manifest. For security reasons, contact only the configured instance, and fail for URLs that don't
	 * belong to it.
	 * @return One record per URL, in the same order as InUrls' arrays.
	 */
	virtual TFuture<TValueOrError<FSensitiveDataRecords, FSensitiveDataRetrievalError>> RetrieveBatch(FSensitiveRecordUrls InUrls) = 0;

	virtual ~ISensitiveDataReader() = default;
};
}
