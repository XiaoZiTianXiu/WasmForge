// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Misc/Optional.h"
#include "PlatformCryptoContextIncludes.h"
#include "Provenance/Interface/Sensitive/ISensitiveDataCollector.h"
#include "Provenance/Interface/Sensitive/ISensitiveProvenanceRecords.h"
#include "Sensitivity/Data/SensitiveDataRecords.h"
#include "Sensitivity/Data/SensitiveRecordUrls.h"
#include "Sensitivity/Errors/SensitiveDataStoreError.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance::Sensitivity { class ISensitiveDataStoreTransaction; }

namespace UE::AssetProvenance
{
/**
 * Turns what IDataProvenance::CollectSensitiveInfo hands over into salted records, stores them, and tells signing where
 * each one went. One per signing call.
 */
class FSensitiveDataUpload : public ISensitiveDataCollector, public ISensitiveProvenanceRecords, public FNoncopyable
{
public:

	//~ Begin ISensitiveDataCollector Interface
	virtual void CollectPrompt(const FPrompt& InPrompt, FSensitiveDataHandle InHandle) override;
	virtual void CollectCustomData(const FRawInstancedStruct& InData, FSensitiveDataHandle InHandle) override;
	//~ End ISensitiveDataCollector Interface

	//~ Begin ISensitiveProvenanceRecords Interface
	virtual TOptional<FSensitiveManifestReference> GetReference(FSensitiveDataHandle InHandle) const override;
	//~ End ISensitiveProvenanceRecords Interface

	/** @return True if a salt could not be generated for a collected value, which then has no record. */
	bool HasMissingSalts() const { return bHasMissingSalts; }

	/** Stores every record through InTransaction, waiting for the backend. GetReference answers only after this succeeded. */
	TValueOrError<void, Sensitivity::FSensitiveDataStoreError> Store(Sensitivity::ISensitiveDataStoreTransaction& InTransaction);

private:

	Sensitivity::FSensitiveDataRecords Records;

	/** Indexes Records.Strings. */
	TMap<FSensitiveDataHandle, int32> StringIndices;

	/** Indexes Records.Blobs. */
	TMap<FSensitiveDataHandle, int32> BlobIndices;

	/** Set once Store succeeded. */
	TOptional<Sensitivity::FSensitiveRecordUrls> Urls;

	/** Generates the salt of every collected value. Created when the first value is collected. */
	TUniquePtr<FEncryptionContext> CryptoContext;

	bool bHasMissingSalts = false;
};
}
