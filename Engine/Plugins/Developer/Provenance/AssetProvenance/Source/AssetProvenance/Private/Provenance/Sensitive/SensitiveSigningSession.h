// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Sensitive/SensitiveDataCollection.h"
#include "Provenance/Data/Sensitive/SensitiveDataPolicy.h"
#include "Provenance/Sensitive/ESensitiveSigningError.h"
#include "Provenance/Sensitive/SensitiveDataUpload.h"
#include "Sensitivity/Errors/SensitiveDataStoreError.h"
#include "Sensitivity/Interface/ISensitiveDataWriter.h"
#include "Sensitivity/Interface/ISensitiveDataStoreTransaction.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance
{
class IDataProvenance;

/** Makes the writer a signing call stores its sensitive data with. */
using FMakeSensitiveDataWriter = TFunctionRef<TValueOrError<TUniquePtr<Sensitivity::ISensitiveDataWriter>, Sensitivity::FSensitiveDataStoreError>()>;

/**
 * Prepares the sensitive data of one signing call and creates the FSensitiveDataPolicy to sign with.
 *
 * Finds the sensitive values of the working manifest. If there are any, it stores them (creating the writer only then),
 * leaves them out, or refuses to sign, depending on the Begin function used.
 *
 * Call Commit just before the signed result becomes visible: it makes stored records permanent.
 * Destroying the session before that cancels them.
 */
class FSensitiveSigningSession : public FNoncopyable
{
public:

	class FPrivateToken { friend FSensitiveSigningSession; };

	FSensitiveSigningSession(
		FPrivateToken,
		FSensitiveDataPolicy InPolicy,
		TUniquePtr<FSensitiveDataUpload> InUpload = nullptr,
		TUniquePtr<Sensitivity::ISensitiveDataWriter> InWriter = nullptr,
		TUniquePtr<Sensitivity::ISensitiveDataStoreTransaction> InTransaction = nullptr
		);

	/**
	 * Collects the sensitive data of InProvenance's working manifest and stores it, waiting for the backend.
	 *
	 * @param InService Names the service InMakeWriter makes a writer of. Written into the signed manifest.
	 * @param InMakeWriter Called only if the working manifest holds sensitive data.
	 */
	static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginStoring(
		const IDataProvenance& InProvenance, FName InService, FMakeSensitiveDataWriter InMakeWriter
		);

	/** Signs without the sensitive data of InProvenance's working manifest. */
	static TUniquePtr<FSensitiveSigningSession> BeginDropping(const IDataProvenance& InProvenance);

	/** Fails with NotStorable if InProvenance's working manifest holds sensitive data. */
	static TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginRefusing(const IDataProvenance& InProvenance);

	/** Pass to the signing call. */
	const FSensitiveDataPolicy& GetPolicy() const { return Policy; }
	/** @return Whether records were stored, in which case the signed result may only become visible after Commit. */
	bool HasStoredData() const { return Transaction.IsValid(); }
	/** @return Whether signing leaves sensitive data out. */
	bool HasDroppedData() const { return Policy.ShouldDrop(); }

	/**
	 * Makes what was stored permanent, waiting for the backend. Call at most once.
	 * @return True if nothing was stored; false, logged, if the backend refused.
	 */
	bool Commit();

private:

	/** The stored records. Policy's sign args point into it and tell signing each value's URL and salt. Null unless records were stored. */
	const TUniquePtr<FSensitiveDataUpload> Upload;

	/** What the records were stored with. Null unless records were stored. */
	const TUniquePtr<Sensitivity::ISensitiveDataWriter> Writer;

	/**
	 * What the records were stored through. Commit makes them permanent; destroying it unfinished cancels them, so a failed
	 * signature leaves nothing in the backend. Declared after Writer, which it must not outlive.
	 */
	const TUniquePtr<Sensitivity::ISensitiveDataStoreTransaction> Transaction;

	const FSensitiveDataPolicy Policy;
};
}
