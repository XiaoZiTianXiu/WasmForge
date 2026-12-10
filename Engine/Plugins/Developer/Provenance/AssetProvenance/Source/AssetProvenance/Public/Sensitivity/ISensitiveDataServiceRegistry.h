// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance::Sensitivity
{
class ISensitiveDataStorageService;

/**
 * The storage services available in this editor, each under a name that never changes.
 *
 * Entry point of the sensitive data storage API, which stores values outside of where they are used and hands them back:
 * - ISensitiveDataStorageService creates an ISensitiveDataWriter, or opens an ISensitiveDataReader, for one backend instance;
 * - ISensitiveDataWriter stores FSensitiveDataRecords, directly or through an ISensitiveDataStoreTransaction;
 * - ISensitiveDataReader retrieves them again by FSensitiveURL;
 * - every record carries an FSalt, stored next to its value.
 *
 * Get the registry from IAssetProvenanceModule::GetSensitiveDataServiceRegistry. Game thread only.
 */
class ISensitiveDataServiceRegistry
{
public:

	/**
	 * Registers InService under InIdentifier, which is written into data that refers to it, so it must never change.
	 * Ensures and does nothing if InIdentifier is already registered.
	 */
	virtual void Register(FName InIdentifier, const TSharedRef<ISensitiveDataStorageService>& InService) = 0;

	/**
	 * Unregisters the service registered under InIdentifier. Data naming it can no longer have its values retrieved.
	 * Ensures and does nothing if InIdentifier is not registered.
	 */
	virtual void Unregister(FName InIdentifier) = 0;

	/** @return Null if no service is registered under InIdentifier. */
	virtual TSharedPtr<ISensitiveDataStorageService> Find(FName InIdentifier) const = 0;

	/** @return Every registered identifier, in registration order. */
	virtual TArray<FName> GetNames() const = 0;

	virtual ~ISensitiveDataServiceRegistry() = default;
};
}
