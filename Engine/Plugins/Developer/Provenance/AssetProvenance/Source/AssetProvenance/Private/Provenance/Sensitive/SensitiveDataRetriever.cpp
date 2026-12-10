// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveDataRetriever.h"

#include "Async/Async.h"
#include "HAL/UnrealMemory.h"
#include "IAssetProvenanceModule.h"
#include "Provenance/Data/Sensitive/RawInstancedStruct.h"
#include "Provenance/Data/Sensitive/SensitiveContextData.h"
#include "Provenance/Interface/Read/IProvenanceReader.h"
#include "Provenance/Interface/Read/IUnrealManifestReader.h"
#include "Provenance/Interface/Sensitive/ISensitiveManifestDataExchange.h"
#include "Provenance/Utils/ErrorCodeUtils.h"
#include "Sensitivity/ISensitiveDataServiceRegistry.h"
#include "Sensitivity/Interface/ISensitiveDataReader.h"
#include "Sensitivity/Interface/ISensitiveDataStorageService.h"

namespace UE::AssetProvenance::SensitiveDataRetrieverDetail
{
using FPromptResult = TValueOrError<FPrompt, FSensitiveProvenanceRetrievalError>;
using FCustomDataResult = TValueOrError<FInstancedStruct, FSensitiveProvenanceRetrievalError>;
using FRecordsResult = TValueOrError<Sensitivity::FSensitiveDataRecords, Sensitivity::FSensitiveDataRetrievalError>;

static FSensitiveProvenanceRetrievalError MakeRetrievalError(
	ESensitiveProvenanceRetrievalErrorCode InErrorCode, const Sensitivity::FSensitiveURL& InUrl, const TCHAR* InWhat
	)
{
	return FSensitiveProvenanceRetrievalError{ InErrorCode, FString::Printf(TEXT("'%s': %s"), *InUrl.Url, InWhat) };
}

static FSensitiveProvenanceRetrievalError ToRetrievalError(const Sensitivity::FSensitiveDataRetrievalError& InStorageError)
{
	const ESensitiveProvenanceRetrievalErrorCode ErrorCode = ErrorCodeUtils::ToSensitiveProvenanceRetrievalErrorCode(InStorageError.ErrorCode);
	return FSensitiveProvenanceRetrievalError{ ErrorCode, InStorageError.Message };
}

/** @return The error for a value that did not validate, or unset if it did. */
static TOptional<FSensitiveProvenanceRetrievalError> ToRetrievalError(ESensitiveDataValidationCode InCode, const Sensitivity::FSensitiveURL& InUrl)
{
	static_assert(static_cast<int32>(ESensitiveDataValidationCode::Count) == 4, "ESensitiveDataValidationCode gained a value; handle it below.");
	switch (InCode)
	{
	case ESensitiveDataValidationCode::Valid:
		return {};
	case ESensitiveDataValidationCode::UnknownUrl:
		return MakeRetrievalError(
			ESensitiveProvenanceRetrievalErrorCode::UnknownUrl, InUrl, TEXT("the manifest does not reference this URL as this kind of value")
			);
	case ESensitiveDataValidationCode::HashMismatch:
		return MakeRetrievalError(ESensitiveProvenanceRetrievalErrorCode::HashMismatch, InUrl, TEXT("the value was modified after it was recorded"));
	case ESensitiveDataValidationCode::UnsupportedAlgorithm:
		return MakeRetrievalError(
			ESensitiveProvenanceRetrievalErrorCode::GenericError, InUrl, TEXT("the manifest names a hash algorithm this build does not compute")
			);
	default:
		checkNoEntry();
		return MakeRetrievalError(ESensitiveProvenanceRetrievalErrorCode::GenericError, InUrl, TEXT("unknown validation result"));
	}
}

/** @return The manifest's exchange, or null for a manifest Unreal did not write, which references no sensitive data. */
static const ISensitiveManifestDataExchange* FindExchange(const IProvenanceReader& InReader, int32 InManifestIndex)
{
	const IUnrealManifestReader* const Manifest = InReader.GetUnrealManifestReader(InManifestIndex);
	return Manifest ? &Manifest->GetSensitiveDataExchange() : nullptr;
}

/** @return Whether a service that could not open a reader for this reason may open one on a later try. */
static bool IsTemporary(Sensitivity::ESensitiveDataRetrievalErrorCode InErrorCode)
{
	using Sensitivity::ESensitiveDataRetrievalErrorCode;

	static_assert(static_cast<int32>(ESensitiveDataRetrievalErrorCode::Count) == 4, "ESensitiveDataRetrievalErrorCode gained a value.");
	switch (InErrorCode)
	{
	case ESensitiveDataRetrievalErrorCode::PermissionDenied:
		[[fallthrough]];
	case ESensitiveDataRetrievalErrorCode::Unavailable:
		return true;
	case ESensitiveDataRetrievalErrorCode::NotFound:
		[[fallthrough]];
	case ESensitiveDataRetrievalErrorCode::GenericError:
		return false;
	default:
		checkNoEntry();
		return false;
	}
}

/**
 * Opens InService's reader for InServiceData into InOutState. Any failure that is not temporary means the service data is
 * unusable, and is remembered as InvalidContextData.
 * @return The error to report for this request only, when the failure is temporary.
 */
static TOptional<FSensitiveProvenanceRetrievalError> OpenReader(
	FSensitiveDataRetrieverState& InOutState, Sensitivity::ISensitiveDataStorageService& InService, const FInstancedStruct& InServiceData
	)
{
	using namespace Sensitivity;

	TValueOrError<TUniquePtr<ISensitiveDataReader>, FSensitiveDataRetrievalError> Opened = InService.OpenSensitiveDataReader(InServiceData);
	if (Opened.HasValue())
	{
		InOutState.Reader = Opened.StealValue();
		return {};
	}

	const FSensitiveDataRetrievalError& Error = Opened.GetError();
	if (IsTemporary(Error.ErrorCode))
	{
		return ToRetrievalError(Error);
	}

	InOutState.SetupError = FSensitiveProvenanceRetrievalError{ ESensitiveProvenanceRetrievalErrorCode::InvalidContextData, Error.Message };
	return {};
}

/**
 * Opens a reader for the records the manifest's context data names. Runs until it succeeds or fails for good; a failure
 * for good is remembered.
 * @return The error to report for this request only, when opening may succeed on a later one.
 */
static TOptional<FSensitiveProvenanceRetrievalError> SetUp(FSensitiveDataRetrieverState& InOutState)
{
	using namespace Sensitivity;

	const IProvenanceReader* const Reader = InOutState.FindReader();
	if (!Reader)
	{
		InOutState.SetupError = FSensitiveProvenanceRetrievalError{
			ESensitiveProvenanceRetrievalErrorCode::ManifestExpired, TEXT("The manifest was replaced before its sensitive data was requested.")
		};
		return {};
	}

	// No reader is needed to answer UnknownUrl for a manifest without sensitive data.
	const ISensitiveManifestDataExchange* const Exchange = FindExchange(*Reader, InOutState.ManifestIndex);
	if (!Exchange || !Exchange->HasSensitiveData())
	{
		return {};
	}

	const FInstancedStruct EmbeddedContextData = Exchange->GetSensitiveContextData();
	const FSensitiveContextData* const ContextData = EmbeddedContextData.GetPtr<FSensitiveContextData>();
	if (!ContextData)
	{
		InOutState.SetupError = FSensitiveProvenanceRetrievalError{
			ESensitiveProvenanceRetrievalErrorCode::InvalidContextData, TEXT("The manifest's context data was not written by AssetProvenance.")
		};
		return {};
	}

	const ISensitiveDataServiceRegistry& Registry = IAssetProvenanceModule::Get().GetSensitiveDataServiceRegistry();
	const TSharedPtr<ISensitiveDataStorageService> Service = Registry.Find(ContextData->Service);
	if (!Service)
	{
		InOutState.SetupError = FSensitiveProvenanceRetrievalError{ ESensitiveProvenanceRetrievalErrorCode::ServiceNotRegistered,
			FString::Printf(TEXT("The manifest's sensitive data is stored by '%s', which is not registered."), *ContextData->Service.ToString()) };
		return {};
	}

	return OpenReader(InOutState, *Service, ContextData->ServiceData);
}

/** @return Why InUrl cannot be requested, or unset if it can. Opens the reader on first use. */
static TOptional<FSensitiveProvenanceRetrievalError> CheckCanRequest(
	FSensitiveDataRetrieverState& InOutState, const Sensitivity::FSensitiveURL& InUrl
	)
{
	if (!InOutState.bIsSetUp)
	{
		// A temporary failure leaves the retriever not set up, so the next request opens the reader again.
		const TOptional<FSensitiveProvenanceRetrievalError> TemporaryError = SetUp(InOutState);
		if (TemporaryError)
		{
			return TemporaryError;
		}
		InOutState.bIsSetUp = true;
	}

	if (InOutState.SetupError)
	{
		return InOutState.SetupError;
	}
	if (!InOutState.Reader)
	{
		return MakeRetrievalError(ESensitiveProvenanceRetrievalErrorCode::UnknownUrl, InUrl, TEXT("the manifest references no sensitive data"));
	}
	return {};
}

/** Overwrites a cached prompt before it is freed. Best effort: copies handed to callers are theirs. */
static void Scrub(FString& InOutText)
{
	TArray<TCHAR, FString::AllocatorType>& Chars = InOutText.GetCharArray();
	FMemory::Memzero(Chars.GetData(), Chars.Num() * sizeof(TCHAR));
}

static const ISensitiveManifestDataExchange* GetExchange(const TSharedPtr<FSensitiveDataRetrieverState>& InState)
{
    if (!InState)
    {
    	return nullptr;
    }
    
    const IProvenanceReader* const Reader = InState->FindReader();
    return Reader ? FindExchange(*Reader, InState->ManifestIndex) : nullptr;
}

/**
 * Requests InUrls and completes InPromise on the game thread, where the manifest's exchange lives.
 * @param InMakeValue Validates the records against the manifest and turns them into the value to hand out, or an error.
 */
template<typename ResultType, typename MakeValueType>
static TFuture<ResultType> Request(
	const TSharedRef<FSensitiveDataRetrieverState>& InState,
	const Sensitivity::FSensitiveURL& InUrl,
	Sensitivity::FSensitiveRecordUrls InUrls,
	MakeValueType InMakeValue
	)
{
	const TSharedRef<TPromise<ResultType>> Promise = MakeShared<TPromise<ResultType>>();
	TFuture<ResultType> Future = Promise->GetFuture();

	const TWeakPtr<FSensitiveDataRetrieverState> WeakState = InState;
	// The state, which owns the reader, is held until the backend answered, even if the retriever is destroyed first.
	InState->Reader->RetrieveBatch(MoveTemp(InUrls)).Next(
		[WeakState, InUrl, Promise, KeepReaderAlive = InState, MakeValue = MoveTemp(InMakeValue)](FRecordsResult InRecords) mutable
		{
			AsyncTask(ENamedThreads::GameThread, [WeakState, InUrl, Promise, Records = MoveTemp(InRecords), MakeValue = MoveTemp(MakeValue)]() mutable
			{
				const TSharedPtr<FSensitiveDataRetrieverState> State = WeakState.Pin();
				const ISensitiveManifestDataExchange* const Exchange = GetExchange(State);
				if (!Exchange)
				{
					const FSensitiveProvenanceRetrievalError Error = MakeRetrievalError(
						ESensitiveProvenanceRetrievalErrorCode::ManifestExpired,
						InUrl,
						TEXT("the manifest was replaced while the value was retrieved")
						);
					Promise->SetValue(MakeError(Error));
					return;
				}

				if (Records.HasError())
				{
					Promise->SetValue(MakeError(ToRetrievalError(Records.GetError())));
					return;
				}

				Promise->SetValue(MakeValue(*Exchange, *State, Records.StealValue()));
			});
		});
	return Future;
}

static FPromptResult MakePrompt(
	const Sensitivity::FSensitiveURL& InUrl,
	const ISensitiveManifestDataExchange& InExchange,
	FSensitiveDataRetrieverState& InOutState,
	Sensitivity::FSensitiveDataRecords InRecords
	)
{
	if (InRecords.Strings.Num() != 1)
	{
		const FSensitiveProvenanceRetrievalError Error = MakeRetrievalError(
			ESensitiveProvenanceRetrievalErrorCode::GenericError, InUrl, TEXT("the storage service returned the wrong number of records")
			);
		return MakeError(Error);
	}

	FPrompt Prompt(MoveTemp(InRecords.Strings[0].String));
	const ESensitiveDataValidationCode Validation = InExchange.ValidatePrompt(InUrl, Prompt, InRecords.Strings[0].Salt);
	if (const TOptional<FSensitiveProvenanceRetrievalError> Error = ToRetrievalError(Validation, InUrl))
	{
		Scrub(Prompt.Text);
		return MakeError(*Error);
	}

	InOutState.CachedPrompts.Add(InUrl, Prompt);
	return MakeValue(MoveTemp(Prompt));
}

static FCustomDataResult MakeCustomData(
	const Sensitivity::FSensitiveURL& InUrl,
	const ISensitiveManifestDataExchange& InExchange,
	FSensitiveDataRetrieverState& InOutState,
	Sensitivity::FSensitiveDataRecords InRecords
	)
{
	if (InRecords.Blobs.Num() != 1)
	{
		const FSensitiveProvenanceRetrievalError Error = MakeRetrievalError(
			ESensitiveProvenanceRetrievalErrorCode::GenericError, InUrl, TEXT("the storage service returned the wrong number of records")
			);
		return MakeError(Error);
	}

	const FRawInstancedStruct Raw{ MoveTemp(InRecords.Blobs[0].Blob) };
	const ESensitiveDataValidationCode Validation = InExchange.ValidateCustomData(InUrl, Raw, InRecords.Blobs[0].Salt);
	if (const TOptional<FSensitiveProvenanceRetrievalError> Error = ToRetrievalError(Validation, InUrl))
	{
		return MakeError(*Error);
	}

	FInstancedStruct Parsed = InExchange.ParseCustomData(InUrl, Raw);
	if (!Parsed.IsValid())
	{
		const FSensitiveProvenanceRetrievalError Error = MakeRetrievalError(
			ESensitiveProvenanceRetrievalErrorCode::UnknownStruct, InUrl, TEXT("the value names a struct this build does not have")
			);
		return MakeError(Error);
	}

	InOutState.CachedCustomData.Add(InUrl, Parsed);
	return MakeValue(MoveTemp(Parsed));
}
}

namespace UE::AssetProvenance
{
FSensitiveDataRetriever::FSensitiveDataRetriever(FFindProvenanceReader InFindReader, int32 InManifestIndex)
	: State(MakeShared<FSensitiveDataRetrieverState>())
{
	State->FindReader = MoveTemp(InFindReader);
	State->ManifestIndex = InManifestIndex;
}

FSensitiveDataRetriever::~FSensitiveDataRetriever()
{
	for (TPair<Sensitivity::FSensitiveURL, FPrompt>& Cached : State->CachedPrompts)
	{
		SensitiveDataRetrieverDetail::Scrub(Cached.Value.Text);
	}
}

TFuture<TValueOrError<FPrompt, FSensitiveProvenanceRetrievalError>> FSensitiveDataRetriever::GetPrompt(const Sensitivity::FSensitiveURL& InUrl)
{
	using namespace SensitiveDataRetrieverDetail;

	check(IsInGameThread());
	if (const FPrompt* const Cached = State->CachedPrompts.Find(InUrl))
	{
		return MakeFulfilledPromise<FPromptResult>(MakeValue(*Cached)).GetFuture();
	}

	if (const TOptional<FSensitiveProvenanceRetrievalError> Error = CheckCanRequest(*State, InUrl))
	{
		return MakeFulfilledPromise<FPromptResult>(MakeError(*Error)).GetFuture();
	}

	Sensitivity::FSensitiveRecordUrls Urls;
	Urls.StringUrls.Add(InUrl);
	return Request<FPromptResult>(State, InUrl, MoveTemp(Urls),
		[InUrl](
			const ISensitiveManifestDataExchange& InExchange, FSensitiveDataRetrieverState& InOutState, Sensitivity::FSensitiveDataRecords InRecords
			)
		{
			return MakePrompt(InUrl, InExchange, InOutState, MoveTemp(InRecords));
		});
}

TFuture<TValueOrError<FInstancedStruct, FSensitiveProvenanceRetrievalError>> FSensitiveDataRetriever::GetCustomData(
	const Sensitivity::FSensitiveURL& InUrl
	)
{
	using namespace SensitiveDataRetrieverDetail;

	check(IsInGameThread());
	if (const FInstancedStruct* const Cached = State->CachedCustomData.Find(InUrl))
	{
		return MakeFulfilledPromise<FCustomDataResult>(MakeValue(*Cached)).GetFuture();
	}

	if (const TOptional<FSensitiveProvenanceRetrievalError> Error = CheckCanRequest(*State, InUrl))
	{
		return MakeFulfilledPromise<FCustomDataResult>(MakeError(*Error)).GetFuture();
	}

	Sensitivity::FSensitiveRecordUrls Urls;
	Urls.BlobUrls.Add(InUrl);
	return Request<FCustomDataResult>(State, InUrl, MoveTemp(Urls),
		[InUrl](
			const ISensitiveManifestDataExchange& InExchange, FSensitiveDataRetrieverState& InOutState, Sensitivity::FSensitiveDataRecords InRecords
			)
		{
			return MakeCustomData(InUrl, InExchange, InOutState, MoveTemp(InRecords));
		});
}
}
