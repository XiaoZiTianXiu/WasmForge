// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Embed/DataHashSigningUtils.h"

#if WITH_C2PA

#include "C2pa/Context/C2paErrorUtils.h"
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Stream/C2paFileHandleStream.h"
#include "Containers/StringConv.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "LogProvenanceC2PA.h"
#include "Misc/ScopeExit.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ProvenanceC2PA::DataHashSigningDetail
{
/** Everything on the builder API reports success as 0 and every failure as -1. */
constexpr int32 SuccessCode = 0;

/** The calls that hand back bytes report their length, and a failure as -1. */
constexpr int64 ByteCountFailureResult = -1;

/**
 * @return InExcludeRegions as the flat (start, length) pairs c2pa_builder_set_data_hash_exclusions wants.
 *
 * uint64_t rather than uint64: the library takes a pointer, and on Linux the two are distinct types.
 */
static TArray<uint64_t> FlattenExclusions(TConstArrayView<AssetProvenance::FProvenanceExcludeRegion> InExcludeRegions)
{
	TArray<uint64_t> Exclusions;
	Exclusions.Reserve(InExcludeRegions.Num() * 2);
	for (const AssetProvenance::FProvenanceExcludeRegion& Region : InExcludeRegions)
	{
		Exclusions.Add(Region.Offset);
		Exclusions.Add(Region.Size);
	}

	return Exclusions;
}
}

namespace UE::ProvenanceC2PA::DataHashSigningUtils
{
int64 CreateManifestPlaceholder(C2paFFI::FC2paBuilder& InBuilder)
{
	C2paFFI::c2pa_builder_set_no_embed(&InBuilder);

	// The placeholder bytes themselves are of no use: what is wanted is the length, and the space they would fill is set
	// aside in the host rather than written from here.
	const auto FormatUtf8 = StringCast<UTF8CHAR>(Keys::Standard::ManifestStoreMimeType);
	const unsigned char* PlaceholderBytes = nullptr;
	const int64 PlaceholderSize = C2paFFI::c2pa_builder_placeholder(&InBuilder, reinterpret_cast<const char*>(FormatUtf8.Get()), &PlaceholderBytes);
	if (PlaceholderBytes)
	{
		C2paFFI::c2pa_free(PlaceholderBytes);
	}

	if (PlaceholderSize == DataHashSigningDetail::ByteCountFailureResult)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not fix the size of the manifest. %ls", *C2paErrorUtils::ConsumeLastError());
		return 0;
	}

	if (PlaceholderSize <= 0)
	{
		// An empty placeholder means the library decided this format needs none, which here is a failure: there would be
		// nothing to reserve and nowhere to store the manifest.
		UE_LOGF(LogProvenanceC2PA, Warning, "The library fixed the manifest at no size at all, so there is nothing to store.");
		return 0;
	}

	UE_LOGF(LogProvenanceC2PA, Verbose, "The manifest will occupy %" INT64_FMT " bytes.", PlaceholderSize);
	return PlaceholderSize;
}

bool SignAgainstHost(
	C2paFFI::FC2paBuilder& InBuilder,
	IFileHandle& InHostFile,
	TConstArrayView<AssetProvenance::FProvenanceExcludeRegion> InExcludeRegions,
	int64 InExpectedSize,
	TArray<uint8>& OutManifest
	)
{
	if (InExcludeRegions.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Nothing was left out of the host's hash, so storing the manifest in it would break the binding it just made.");
		return false;
	}

	const TArray<uint64_t> Exclusions = DataHashSigningDetail::FlattenExclusions(InExcludeRegions);
	// The count is of ranges rather than of values, so it is half of what the flattened array holds.
	const uintptr_t ExclusionCount = static_cast<uintptr_t>(InExcludeRegions.Num());
	if (C2paFFI::c2pa_builder_set_data_hash_exclusions(&InBuilder, Exclusions.GetData(), ExclusionCount) != DataHashSigningDetail::SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not exclude the manifest's own bytes from its hash. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	const TUniquePtr<FC2paFileHandleStream> HostStream = FC2paFileHandleStream::Create(InHostFile);
	if (!HostStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not wrap the host file in a C2PA stream. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	const auto FormatUtf8 = StringCast<UTF8CHAR>(Keys::Standard::ManifestStoreMimeType);
	const int32 UpdateHashErrorCode = C2paFFI::c2pa_builder_update_hash_from_stream(
		&InBuilder, reinterpret_cast<const char*>(FormatUtf8.Get()), HostStream->GetStream()
		);
	if (UpdateHashErrorCode != DataHashSigningDetail::SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not hash the host file into the manifest. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// No signer argument: this call takes it from the builder's context. @see C2paContextUtils::CreateSigningContext
	const unsigned char* ManifestBytes = nullptr;
	const int64 ManifestSize = C2paFFI::c2pa_builder_sign_embeddable(&InBuilder, reinterpret_cast<const char*>(FormatUtf8.Get()), &ManifestBytes);
	if (ManifestSize == DataHashSigningDetail::ByteCountFailureResult || !ManifestBytes)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not sign the manifest against the host file. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(ManifestBytes); };

	// Checked rather than trusted: signing only ever pads the manifest up to the size the placeholder fixed, so one that
	// came out longer is handed back as it is and would no longer fit where the binding says it goes.
	if (ManifestSize != InExpectedSize)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "The signed manifest is %" INT64_FMT " bytes where it was fixed at %" INT64_FMT ".",
			ManifestSize, InExpectedSize
			);
		return false;
	}

	TArray<uint8> Manifest;
	Manifest.Append(ManifestBytes, static_cast<int32>(ManifestSize));
	OutManifest = MoveTemp(Manifest);
	return true;
}

bool SignDetached(C2paFFI::FC2paBuilder& InBuilder, IFileHandle& InContent, FStringView InFormat, TArray<uint8>& OutManifest)
{
	if (!InContent.Seek(0))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not seek to the start of the content to bind the manifest to it.");
		return false;
	}

	const TUniquePtr<FC2paFileHandleStream> ContentStream = FC2paFileHandleStream::Create(InContent);
	if (!ContentStream)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not wrap the content in a C2PA stream. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// No placeholder and no exclusions, so the DataHash covers every byte of the content.
	const FString Format(InFormat);
	const auto FormatUtf8 = StringCast<UTF8CHAR>(*Format);
	const int32 UpdateHashErrorCode = C2paFFI::c2pa_builder_update_hash_from_stream(
		&InBuilder, reinterpret_cast<const char*>(FormatUtf8.Get()), ContentStream->GetStream()
		);
	if (UpdateHashErrorCode != DataHashSigningDetail::SuccessCode)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not hash the '%ls' content into the manifest. %ls", *Format, *C2paErrorUtils::ConsumeLastError());
		return false;
	}

	// The manifest store format rather than the content's: signing composes the manifest for that format, and a bare
	// store is what a sidecar holds.
	const auto StoreFormatUtf8 = StringCast<UTF8CHAR>(Keys::Standard::ManifestStoreMimeType);
	const unsigned char* ManifestBytes = nullptr;
	const int64 ManifestSize = C2paFFI::c2pa_builder_sign_embeddable(
		&InBuilder, reinterpret_cast<const char*>(StoreFormatUtf8.Get()), &ManifestBytes
		);
	if (ManifestSize == DataHashSigningDetail::ByteCountFailureResult || !ManifestBytes)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not sign the manifest against the content. %ls", *C2paErrorUtils::ConsumeLastError());
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(ManifestBytes); };

	TArray<uint8> Manifest;
	Manifest.Append(ManifestBytes, static_cast<int32>(ManifestSize));
	OutManifest = MoveTemp(Manifest);
	return true;
}
}

#endif // WITH_C2PA
