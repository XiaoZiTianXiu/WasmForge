// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveDataUpload.h"

#include "Containers/Set.h"
#include "Internationalization/Internationalization.h"
#include "LogAssetProvenance.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Sensitive/RawInstancedStruct.h"
#include "Provenance/Data/Sensitive/SensitiveManifestReference.h"
#include "Provenance/Sensitive/SensitiveStoreWaitUtils.h"
#include "Sensitivity/SaltGenerationUtils.h"
#include "Sensitivity/Data/Salt.h"
#include "Sensitivity/Interface/ISensitiveDataStoreTransaction.h"

namespace UE::AssetProvenance::SensitiveDataUploadDetail
{
template<typename RecordType>
static TOptional<FSensitiveManifestReference> FindReference(
	const TMap<FSensitiveDataHandle, int32>& InIndices,
	const TArray<RecordType>& InRecords,
	const TArray<Sensitivity::FSensitiveURL>& InUrls,
	FSensitiveDataHandle InHandle
	)
{
	const int32* const Index = InIndices.Find(InHandle);
	if (!Index || !InUrls.IsValidIndex(*Index))
	{
		return {};
	}

	return FSensitiveManifestReference{ .Url = InUrls[*Index], .Salt = InRecords[*Index].Salt };
}

/** @return A salt from InOutContext, creating the context on first use, or unset with the reason logged. */
static TOptional<Sensitivity::FSalt> GenerateSalt(TUniquePtr<FEncryptionContext>& InOutContext)
{
	if (!InOutContext)
	{
		InOutContext = Sensitivity::SaltGenerationUtils::CreateContext();
	}
	return InOutContext ? Sensitivity::SaltGenerationUtils::Generate(*InOutContext) : TOptional<Sensitivity::FSalt>();
}

static bool HasUrlPerRecord(const Sensitivity::FSensitiveDataRecords& InRecords, const Sensitivity::FSensitiveRecordUrls& InUrls)
{
	return InUrls.StringUrls.Num() == InRecords.Strings.Num() && InUrls.BlobUrls.Num() == InRecords.Blobs.Num();
}

/** @return Whether every URL is non-empty and names one record only. */
static bool HasDistinctUrls(const Sensitivity::FSensitiveRecordUrls& InUrls)
{
	TArray<Sensitivity::FSensitiveURL> All = InUrls.StringUrls;
	All.Append(InUrls.BlobUrls);
	const TSet<Sensitivity::FSensitiveURL> Distinct(All);
	return Distinct.Num() == All.Num() && !Distinct.Contains(Sensitivity::FSensitiveURL());
}
}

namespace UE::AssetProvenance
{
void FSensitiveDataUpload::CollectPrompt(const FPrompt& InPrompt, FSensitiveDataHandle InHandle)
{
	using namespace Sensitivity;

	const TOptional<FSalt> Salt = SensitiveDataUploadDetail::GenerateSalt(CryptoContext);
	if (!Salt)
	{
		bHasMissingSalts = true;
		return;
	}

	const int32 Index = Records.Strings.Add(FSensitiveRecord_String{ FSensitiveRecordBase{ *Salt }, InPrompt.Text });
	StringIndices.Add(InHandle, Index);
}

void FSensitiveDataUpload::CollectCustomData(const FRawInstancedStruct& InData, FSensitiveDataHandle InHandle)
{
	using namespace Sensitivity;

	const TOptional<FSalt> Salt = SensitiveDataUploadDetail::GenerateSalt(CryptoContext);
	if (!Salt)
	{
		bHasMissingSalts = true;
		return;
	}

	const int32 Index = Records.Blobs.Add(FSensitiveRecord_Blob{ FSensitiveRecordBase{ *Salt }, InData.Payload });
	BlobIndices.Add(InHandle, Index);
}

TOptional<FSensitiveManifestReference> FSensitiveDataUpload::GetReference(FSensitiveDataHandle InHandle) const
{
	using namespace SensitiveDataUploadDetail;

	if (!Urls)
	{
		return {};
	}

	const TOptional<FSensitiveManifestReference> String = FindReference(StringIndices, Records.Strings, Urls->StringUrls, InHandle);
	return String ? String : FindReference(BlobIndices, Records.Blobs, Urls->BlobUrls, InHandle);
}

TValueOrError<void, Sensitivity::FSensitiveDataStoreError> FSensitiveDataUpload::Store(Sensitivity::ISensitiveDataStoreTransaction& InTransaction)
{
	using namespace Sensitivity;

	const FText TaskText = NSLOCTEXT("AssetProvenance", "StoringSensitiveData", "Storing sensitive provenance data...");
	TFuture<TValueOrError<FSensitiveRecordUrls, FSensitiveDataStoreError>> Request = InTransaction.Store(Records);
	TValueOrError<FSensitiveRecordUrls, FSensitiveDataStoreError> Stored = SensitiveStoreWaitUtils::WaitForStore(MoveTemp(Request), TaskText);
	if (Stored.HasError())
	{
		return MakeError(Stored.StealError());
	}

	if (!SensitiveDataUploadDetail::HasUrlPerRecord(Records, Stored.GetValue()))
	{
		const FString Message = TEXT("The storage service returned a different number of URLs than records it was given.");
		return MakeError(FSensitiveDataStoreError{ .ErrorCode = ESensitiveDataStoreErrorCode::GenericError, .Message = Message });
	}

	if (!SensitiveDataUploadDetail::HasDistinctUrls(Stored.GetValue()))
	{
		const FString Message = TEXT("The storage service returned an empty URL, or the same URL for two records.");
		return MakeError(FSensitiveDataStoreError{ .ErrorCode = ESensitiveDataStoreErrorCode::GenericError, .Message = Message });
	}

	Urls = Stored.StealValue();
	return MakeValue();
}
}
