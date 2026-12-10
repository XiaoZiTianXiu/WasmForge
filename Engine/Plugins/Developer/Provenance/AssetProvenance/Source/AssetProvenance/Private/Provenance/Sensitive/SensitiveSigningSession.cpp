// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveSigningSession.h"

#include "LogAssetProvenance.h"
#include "Provenance/Data/Sensitive/SensitiveContextData.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Provenance/Sensitive/SensitiveStoreWaitUtils.h"
#include "StructUtils/InstancedStruct.h"

namespace UE::AssetProvenance::SensitiveSigningSessionDetail
{
/** Stores what InUpload collected with InWriter, waiting for the backend. @return The transaction to commit. */
static TValueOrError<TUniquePtr<Sensitivity::ISensitiveDataStoreTransaction>, ESensitiveSigningError> StoreRecords(
	FSensitiveDataUpload& InUpload, Sensitivity::ISensitiveDataWriter& InWriter, FName InService
	)
{
	using namespace Sensitivity;

	TUniquePtr<ISensitiveDataStoreTransaction> Transaction = InWriter.CreateStoreTransaction();
	if (!Transaction->CanCancel())
	{
		UE_LOGF(LogAssetProvenance, Log, "The storage service '%ls' does not support transactions, so a signature that fails after storing leaves its records behind.",
			*InService.ToString()
			);
	}

	const TValueOrError<void, FSensitiveDataStoreError> Stored = InUpload.Store(*Transaction);
	if (Stored.HasError())
	{
		UE_LOGF(LogAssetProvenance, Warning, "The sensitive provenance data could not be stored, so it was not signed. %ls",
			*Stored.GetError().Message
			);
		return MakeError(ESensitiveSigningError::StoreFailed);
	}

	return MakeValue(MoveTemp(Transaction));
}

/** @return The policy that references the records InUpload stored with InWriter. */
static FSensitiveDataPolicy MakeSignArgs(
	FSensitiveDataUpload& InUpload,
	const FSensitiveDataCollection& InCollection,
	FName InService,
	const Sensitivity::ISensitiveDataWriter& InWriter
	)
{
	FSensitiveContextData ContextData;
	ContextData.Service = InService;
	ContextData.ServiceData = InWriter.GetServiceData();
	return FSensitivitySignArgs
	{
		.Records = &InUpload,
		.Collection = InCollection,
		.ContextData = FInstancedStruct::Make(ContextData)
	};
}
}

namespace UE::AssetProvenance
{
FSensitiveSigningSession::FSensitiveSigningSession(
	FPrivateToken,
	FSensitiveDataPolicy InPolicy,
	TUniquePtr<FSensitiveDataUpload> InUpload,
	TUniquePtr<Sensitivity::ISensitiveDataWriter> InWriter,
	TUniquePtr<Sensitivity::ISensitiveDataStoreTransaction> InTransaction
	)
	: Upload(MoveTemp(InUpload))
	, Writer(MoveTemp(InWriter))
	, Transaction(MoveTemp(InTransaction))
	, Policy(MoveTemp(InPolicy))
{
}

TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> FSensitiveSigningSession::BeginStoring(
	const IDataProvenance& InProvenance, FName InService, FMakeSensitiveDataWriter InMakeWriter
	)
{
	using namespace SensitiveSigningSessionDetail;
	using namespace Sensitivity;

	TUniquePtr<FSensitiveDataUpload> Upload = MakeUnique<FSensitiveDataUpload>();
	const FSensitiveDataCollection Collection = InProvenance.CollectSensitiveInfo(*Upload);
	if (Upload->HasMissingSalts())
	{
		return MakeError(ESensitiveSigningError::SaltUnavailable);
	}

	if (Collection.Handles.IsEmpty())
	{
		return MakeValue(MakeUnique<FSensitiveSigningSession>(FPrivateToken(), FSensitiveDataPolicy::RequireNone()));
	}

	TValueOrError<TUniquePtr<ISensitiveDataWriter>, FSensitiveDataStoreError> MadeWriter = InMakeWriter();
	if (MadeWriter.HasError())
	{
		UE_LOGF(LogAssetProvenance, Warning, "The storage service could not prepare to store the sensitive provenance data, so it was not signed. %ls",
			*MadeWriter.GetError().Message
			);
		return MakeError(ESensitiveSigningError::StoreFailed);
	}

	TUniquePtr<ISensitiveDataWriter> Writer = MadeWriter.StealValue();
	TValueOrError<TUniquePtr<ISensitiveDataStoreTransaction>, ESensitiveSigningError> Transaction = StoreRecords(*Upload, *Writer, InService);
	if (Transaction.HasError())
	{
		return MakeError(Transaction.GetError());
	}

	const FSensitiveDataPolicy Policy = MakeSignArgs(*Upload, Collection, InService, *Writer);
	return MakeValue(MakeUnique<FSensitiveSigningSession>(FPrivateToken(), Policy, MoveTemp(Upload), MoveTemp(Writer), Transaction.StealValue()));
}

TUniquePtr<FSensitiveSigningSession> FSensitiveSigningSession::BeginDropping(const IDataProvenance& InProvenance)
{
	const FSensitiveDataPolicy Policy = InProvenance.HasSensitiveInfo() ? FSensitiveDataPolicy::Drop() : FSensitiveDataPolicy::RequireNone();
	return MakeUnique<FSensitiveSigningSession>(FPrivateToken(), Policy);
}

TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> FSensitiveSigningSession::BeginRefusing(
	const IDataProvenance& InProvenance
	)
{
	if (InProvenance.HasSensitiveInfo())
	{
		return MakeError(ESensitiveSigningError::NotStorable);
	}

	return MakeValue(MakeUnique<FSensitiveSigningSession>(FPrivateToken(), FSensitiveDataPolicy::RequireNone()));
}

bool FSensitiveSigningSession::Commit()
{
	if (!Transaction)
	{
		return true;
	}

	const FText TaskText = NSLOCTEXT("AssetProvenance", "CommittingSensitiveData", "Committing sensitive provenance data...");
	TFuture<TValueOrError<void, Sensitivity::FSensitiveDataStoreError>> Request = Transaction->Commit();
	const TValueOrError<void, Sensitivity::FSensitiveDataStoreError> Committed = SensitiveStoreWaitUtils::WaitForStore(MoveTemp(Request), TaskText);
	if (Committed.HasError())
	{
		UE_LOGF(LogAssetProvenance, Warning, "The stored sensitive provenance data could not be committed, so the signature was discarded. %ls",
			*Committed.GetError().Message
			);
		return false;
	}

	return true;
}
}
