// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Sensitivity/Data/SensitiveDataRecords.h"
#include "Sensitivity/Data/SensitiveRecordUrls.h"
#include "Sensitivity/Errors/SensitiveDataStoreError.h"
#include "Sensitivity/Interface/ISensitiveDataStoreTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance::Sensitivity
{
/**
 * Stores records in one backend instance. Created by ISensitiveDataStorageService::CreateSensitiveDataWriter.
 * Futures are fulfilled without the game thread: the asset level waits on them from it.
 */
class ISensitiveDataWriter
{
public:

	/**
	 * Stores every record. Fails as a whole.
	 * @return One URL per record, in the same order as InData's arrays. Each must be non-empty and differ from every other record's,
	 * even for records holding the same data; signing fails otherwise. Each must also follow the rules on FSensitiveURL.
	 */
	virtual TFuture<TValueOrError<FSensitiveRecordUrls, FSensitiveDataStoreError>> Store(FSensitiveDataRecords InData) = 0;

	/**
	 * What ISensitiveDataStorageService::OpenSensitiveDataReader needs to read these records again.
	 *
	 * Written in plaintext into the public manifest. For security reasons, it must not contain secrets, such as tokens or
	 * keys. It must identify, not locate: ids that survive renames, never hosts or other endpoints, and nothing that names a
	 * project, asset or user.
	 */
	virtual FInstancedStruct GetServiceData() const = 0;

	/**
	 * Starts a transaction to store records through. The default stores straight away through Store, cannot cancel, and its
	 * Commit and Cancel do nothing. Override it for a backend that can roll records back.
	 * @return Never null. Must not outlive this writer.
	 */
	ASSETPROVENANCE_API virtual TUniquePtr<ISensitiveDataStoreTransaction> CreateStoreTransaction();

	virtual ~ISensitiveDataWriter() = default;
};
}
