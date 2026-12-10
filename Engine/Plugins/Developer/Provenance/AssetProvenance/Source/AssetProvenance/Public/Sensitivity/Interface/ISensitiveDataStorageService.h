// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sensitivity/Errors/SensitiveDataRetrievalError.h"
#include "Sensitivity/Errors/SensitiveDataStoreError.h"
#include "Sensitivity/Interface/ISensitiveDataReader.h"
#include "Sensitivity/Interface/ISensitiveDataWriter.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

struct FInstancedStruct;

namespace UE::AssetProvenance::Sensitivity
{
struct FUnrealAssetStorageArgs;

/**
 * A kind of backend, registered with IAssetProvenanceModule under an FName that is written into every manifest.
 * Only writers store, and they are created from the service's own configuration. Readers are opened from data read back
 * from manifests, which anyone can write.
 */
class ISensitiveDataStorageService
{
public:

	/** Stores an asset's data. Takes where to store from the service's configuration, never from a manifest. */
	virtual TValueOrError<TUniquePtr<ISensitiveDataWriter>, FSensitiveDataStoreError> CreateSensitiveDataWriter(
		const FUnrealAssetStorageArgs& InArgs
		) = 0;
	// TODO UE-405150: Create a factory function for sensitive data that is not associated with any FSoftObjectPath / .uassets directly.

	/**
	 * Reads the records a manifest references.
	 * @param InServiceData What ISensitiveDataWriter::GetServiceData returned, read back from a manifest, which anyone can
	 * write. For security reasons, treat it as untrusted: accept it only if it names data of the instance this service is
	 * configured for, and take every host to contact from that configuration, never from InServiceData.
	 * @return The reader, or why not. Unavailable and PermissionDenied are tried again on the next request; any other error
	 * means InServiceData cannot be used, and is reported as InvalidContextData from then on.
	 */
	virtual TValueOrError<TUniquePtr<ISensitiveDataReader>, FSensitiveDataRetrievalError> OpenSensitiveDataReader(
		const FInstancedStruct& InServiceData
		) = 0;

	virtual ~ISensitiveDataStorageService() = default;
};
}
