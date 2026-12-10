// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "C2pa/Signing/ManifestVerificationUtils.h"

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "C2pa/Context/C2paContextUtils.h"
#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/Format/FileFormatUtilsC2PA.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Stream/C2paFileHandleStream.h"
#include "C2pa/Stream/C2paMemoryStream.h"
#include "Containers/Set.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "LogProvenanceC2PA.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/UniquePtr.h"

#include <string_view>

namespace UE::ProvenanceC2PA::ManifestVerificationDetail
{
/** @return Whether InEntry, an entry of a report's success / informational / failure list, carries a code and a url. */
static bool TryGetCodeAndUrl(const TSharedPtr<FJsonValue>& InEntry, FString& OutCode, FString& OutUrl)
{
	const TSharedPtr<FJsonObject>* EntryObject = nullptr;
	return InEntry && InEntry->TryGetObject(EntryObject)
		&& (*EntryObject)->TryGetStringField(TEXT("code"), OutCode)
		&& (*EntryObject)->TryGetStringField(TEXT("url"), OutUrl);
}

/** @return The url of every entry in InEntries that reports InCode. */
static TSet<FString> FindUrlsWithCode(const TArray<TSharedPtr<FJsonValue>>& InEntries, const TCHAR* InCode)
{
	TSet<FString> Urls;
	for (const TSharedPtr<FJsonValue>& Entry : InEntries)
	{
		FString Code;
		FString Url;
		if (TryGetCodeAndUrl(Entry, Code, Url) && Code == InCode)
		{
			Urls.Add(MoveTemp(Url));
		}
	}

	return Urls;
}

/**
 * @return Whether the library has no asset handler that can locate a manifest in InFormat content. False if the list of
 * handled formats could not be read, so that failures are kept.
 */
static bool HasNoManifestLocator(FStringView InFormat)
{
	// The library locates the manifest through a writer for the format, which is the list the builder reports.
	// A lambda rather than the function's address, which on Linux binds before libc2pa_c.so is loaded. See ProvenanceC2PA.Build.cs.
	const TArray<FString> LibraryFormats = FileFormatUtils::ReadLibraryFormats([](uintptr_t* OutCount) { return C2paFFI::c2pa_builder_supported_mime_types(OutCount); });
	if (LibraryFormats.IsEmpty())
	{
		return false;
	}

	return !LibraryFormats.ContainsByPredicate([InFormat](const FString& InLibraryFormat)
	{
		return InFormat.Equals(InLibraryFormat, ESearchCase::IgnoreCase);
	});
}

static TSharedPtr<FJsonObject> ValidateManifestAgainstStream(C2paFFI::C2paStream& InContentStream, FStringView InFormat, const TArray<uint8>& InManifest)
{
	// Its own context rather than the caller's, because this is the one read in the whole flow that has to be verified:
	// the contexts that write provenance data have verification off so they can read their own working stores back.
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateContext();
	if (!Context)
	{
		return nullptr;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	C2paFFI::FC2paReader* const UnboundReader = C2paFFI::c2pa_reader_from_context(Context);
	if (!UnboundReader)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA reader. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	const FString Format(InFormat);
	const auto FormatUtf8 = StringCast<UTF8CHAR>(*Format);

	// c2pa_reader_with_manifest_data_and_stream consumes the reader it is given, releasing it on failure too, so
	// UnboundReader must never be freed here.
	C2paFFI::FC2paReader* const Reader = C2paFFI::c2pa_reader_with_manifest_data_and_stream(
		UnboundReader,
		reinterpret_cast<const char*>(FormatUtf8.Get()),
		&InContentStream,
		InManifest.GetData(),
		static_cast<uintptr_t>(InManifest.Num()));
	if (!Reader)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not check a manifest against the '%ls' content it binds to. %ls",
			*Format, *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Reader); };

	char* const Json = C2paFFI::c2pa_reader_json(Reader);
	if (!Json)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not read back what verifying the manifest produced. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Json); };

	const TSharedRef<TJsonReader<TCHAR>> JsonReader = TJsonReaderFactory<TCHAR>::Create(UTF8_TO_TCHAR(Json));
	TSharedPtr<FJsonObject> Report;
	if (!FJsonSerializer::Deserialize(JsonReader, Report) || !Report)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The verification report could not be parsed.");
		return nullptr;
	}

	return Report;
}
}

namespace UE::ProvenanceC2PA::ManifestVerificationUtils
{
TSharedPtr<FJsonObject> ValidateManifestAgainstContent(IFileHandle& InContent, FStringView InFormat, const TArray<uint8>& InManifest)
{
	const TUniquePtr<FC2paFileHandleStream> ContentStream = FC2paFileHandleStream::Create(InContent);
	if (!ContentStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the content to verify. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	return ManifestVerificationDetail::ValidateManifestAgainstStream(*ContentStream->GetStream(), InFormat, InManifest);
}

TSharedPtr<FJsonObject> ValidateManifestAgainstContent(const TArray<uint8>& InContent, FStringView InFormat, const TArray<uint8>& InManifest)
{
	const TUniquePtr<FC2paMemoryStream> ContentStream = FC2paMemoryStream::CreateForRead(InContent);
	if (!ContentStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not create a C2PA stream over the content to verify. %ls", *C2paErrorUtils::ConsumeLastError());
		return nullptr;
	}

	return ManifestVerificationDetail::ValidateManifestAgainstStream(*ContentStream->GetStream(), InFormat, InManifest);
}

bool DidDataHashMatch(const TSharedRef<FJsonObject>& InReport)
{
	const TSharedPtr<FJsonObject>* ValidationResults = nullptr;
	const TSharedPtr<FJsonObject>* ActiveManifest = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Successes = nullptr;
	if (!InReport->TryGetObjectField(TEXT("validation_results"), ValidationResults)
		|| !(*ValidationResults)->TryGetObjectField(TEXT("activeManifest"), ActiveManifest)
		|| !(*ActiveManifest)->TryGetArrayField(TEXT("success"), Successes))
	{
		return false;
	}

	return Successes->ContainsByPredicate([](const TSharedPtr<FJsonValue>& Success)
	{
		const TSharedPtr<FJsonObject>* SuccessObject = nullptr;
		FString Code;
		return Success && Success->TryGetObject(SuccessObject)
			&& (*SuccessObject)->TryGetStringField(TEXT("code"), Code)
			&& Code == Keys::Library::StatusCodes::DataHashMatchCode;
	});
}

void RemoveManifestLocationMismatch(FJsonObject& InOutValidationResults, FStringView InFormat)
{
	using namespace ManifestVerificationDetail;
	using namespace Keys::Library::StatusCodes;

	// TODO UE-400657: This is a workaround for the v0.90.15 -> v0.91.1 upgrade.
	static_assert(std::string_view(UE_C2PA_LIB_VERSION) == "v0.91.1",
		"The C2PA library version changed. Check whether it still reports assertion.dataHash.mismatch for a manifest signed into a "
		"format it cannot parse (i.e. .uasset), and whether RemoveManifestLocationMismatch is still needed. Then update the version here."
		);

	if (!HasNoManifestLocator(InFormat))
	{
		return;
	}

	const TSharedPtr<FJsonObject>* ActiveManifest = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Successes = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Failures = nullptr;
	if (!InOutValidationResults.TryGetObjectField(TEXT("activeManifest"), ActiveManifest)
		|| !(*ActiveManifest)->TryGetArrayField(TEXT("success"), Successes)
		|| !(*ActiveManifest)->TryGetArrayField(TEXT("failure"), Failures))
	{
		return;
	}

	const TSet<FString> MatchedUrls = FindUrlsWithCode(*Successes, DataHashMatchCode);
	TArray<TSharedPtr<FJsonValue>> RemainingFailures = *Failures;
	const int32 RemovedCount = RemainingFailures.RemoveAll([&MatchedUrls](const TSharedPtr<FJsonValue>& InFailure)
	{
		FString Code;
		FString Url;
		return TryGetCodeAndUrl(InFailure, Code, Url) && Code == DataHashMismatchCode && MatchedUrls.Contains(Url);
	});
	if (RemovedCount == 0)
	{
		return;
	}

	(*ActiveManifest)->SetArrayField(TEXT("failure"), MoveTemp(RemainingFailures));
	UE_LOGF(LogProvenanceC2PA, Verbose, "Removed %d assertion.dataHash.mismatch failure(s) saying the manifest could not be located.", RemovedCount);
}
}

#endif // WITH_C2PA
