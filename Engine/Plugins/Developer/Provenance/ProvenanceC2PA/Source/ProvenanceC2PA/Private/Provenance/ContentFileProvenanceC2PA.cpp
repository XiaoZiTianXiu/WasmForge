// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/ContentFileProvenanceC2PA.h"

#include "LogProvenanceC2PA.h"
#include "Provenance/Data/StaticCapturedIngredientC2PA.h"
#include "Provenance/Read/ReadManifestsC2PA.h"

#if WITH_C2PA
#include "C2pa/C2paFFI.h"
#include "C2pa/Context/C2paContextUtils.h"
#include "Misc/ScopeExit.h"
#include "Provenance/Build/ParentArchiveUtils.h"
#include "Provenance/Store/ManifestStoreSourceC2PA.h"
#include "Provenance/Store/WorkingStoreUtils.h"
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA::ContentFileDetail
{
static FReadManifestsC2PA ReadManifestsFromContent(
	TSharedPtr<FJsonObject> InStore, const TArray<uint8>& InContent, const TArray<uint8>& InDetachedManifest, FStringView InFormat
	)
{
#if WITH_C2PA
	// Verified, unlike a working store archive: a file's signature is what everything read out of it rests on, and a
	// file failing to verify is something the caller wants to hear about rather than something to read past.
	const FManifestStoreSourceC2PA Source{
		.Bytes = InContent,
		.MediaType = FString(InFormat),
		.DetachedManifest = InDetachedManifest.IsEmpty() ? nullptr : &InDetachedManifest,
		.bVerify = true };
	return ReadManifests::BuildManifests(MoveTemp(InStore), Source);
#else
	return FReadManifestsC2PA();
#endif
}

/**
 * Builds a working store describing InContent as it stands, so that another asset can record the file as an ingredient.
 *
 * @param InDetachedManifest The store read from a sidecar, or empty where the store is inside InContent.
 * @return Whether OutArchive was filled, with the reason already logged if not.
 */
static bool CaptureWorkingStore(
	const TArray<uint8>& InContent,
	const TArray<uint8>& InDetachedManifest,
	FStringView InFormat,
	const FEngineIdentitySettings& InEngineIdentity,
	TArray<uint8>& OutArchive)
{
#if WITH_C2PA
	C2paFFI::C2paContext* const Context = C2paContextUtils::CreateContext();
	if (!Context)
	{
		return false;
	}
	ON_SCOPE_EXIT { C2paFFI::c2pa_free(Context); };

	// The library cannot find a manifest that is not inside the content, so it is handed over the way a parent's is. A
	// consumer takes the archive's one ingredient either way.
	if (!InDetachedManifest.IsEmpty())
	{
		return ParentArchiveUtils::CaptureWithDetachedManifest(*Context, InContent, InFormat, InDetachedManifest, OutArchive);
	}

	return WorkingStoreUtils::CaptureWorkingStoreFromContentFile(*Context, InContent, InFormat, InEngineIdentity, OutArchive);
#else
	UE_LOGF(LogProvenanceC2PA, Warning, "This build has no C2PA library, so a content file cannot be captured as an ingredient.");
	return false;
#endif
}
}

namespace UE::ProvenanceC2PA
{
FContentFileProvenanceC2PA::FContentFileProvenanceC2PA(
	TArray<uint8> InContent,
	TArray<uint8> InDetachedManifest,
	FString InFormat,
	TSharedPtr<FJsonObject> InStore,
	TAttribute<FEngineIdentitySettings> InEngineIdentitySettings)
	: Content(MoveTemp(InContent))
	, DetachedManifest(MoveTemp(InDetachedManifest))
	, Format(MoveTemp(InFormat))
	, EngineIdentitySettings(MoveTemp(InEngineIdentitySettings))
	, ManifestReader(ContentFileDetail::ReadManifestsFromContent(MoveTemp(InStore), Content, DetachedManifest, Format))
{
}

const AssetProvenance::IProvenanceReader& FContentFileProvenanceC2PA::Read() const
{
	return ManifestReader;
}

TValueOrError<TSharedRef<AssetProvenance::ICapturedIngredient>, AssetProvenance::FCaptureAsIngredientError> FContentFileProvenanceC2PA::CaptureAsIngredient()
{
	if (!CapturedIngredient.IsNull())
	{
		return MakeValue(MakeShared<FStaticCapturedIngredientC2PA>(CapturedIngredient));
	}

	// No NeedsManifest case, unlike an asset: nothing here holds changes that signing would settle, so a failure below is
	// the library refusing the file rather than the file being asked for too early.
	TArray<uint8> Archive;
	if (!ContentFileDetail::CaptureWorkingStore(Content, DetachedManifest, Format, EngineIdentitySettings.Get(), Archive))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not capture the content file's provenance, so it cannot be recorded as an ingredient.");
		return MakeError(AssetProvenance::FCaptureAsIngredientError(AssetProvenance::ECaptureAsIngredientErrorCode::GenericError));
	}

	CapturedIngredient = FSharedBuffer::Clone(MakeMemoryView(Archive));
	return MakeValue(MakeShared<FStaticCapturedIngredientC2PA>(CapturedIngredient));
}
}
