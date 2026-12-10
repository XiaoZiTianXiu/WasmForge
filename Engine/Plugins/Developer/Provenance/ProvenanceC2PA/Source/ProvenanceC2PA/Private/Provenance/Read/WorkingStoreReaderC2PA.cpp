// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/WorkingStoreReaderC2PA.h"

#include "Dom/JsonObject.h"
#include "LogProvenanceC2PA.h"
#include "Provenance/Data/AssetDataC2PA.h"
#include "Provenance/Read/History/HistoryGenericReaderC2PA.h"
#include "Provenance/Read/History/HistoryUnrealReaderC2PA.h"
#include "Templates/UnrealTemplate.h"

#if WITH_C2PA
#include "C2pa/KeyConstantsC2PA.h"
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#include "Provenance/Store/ManifestStoreSourceC2PA.h"
#include "Provenance/Store/WorkingStoreUtils.h"
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA::WorkingStoreReaderDetail
{
#if WITH_C2PA
/**
 * @return Everything the parent archive says came before this asset's current version.
 *
 * An ingredient archive reads back as a store holding two things: the manifest of the version it describes, together
 * with everything behind that, and a placeholder claim of the archive's own. The placeholder is what the archive was
 * bound to when it was written - an empty asset, signed with a generated certificate - and it says nothing about
 * anything. It is the store's *active* manifest, which is why it cannot simply be reported alongside the rest.
 */
static FReadManifestsC2PA ReadChain(const TArray<uint8>& InParentArchive)
{
	if (InParentArchive.IsEmpty())
	{
		return FReadManifestsC2PA();
	}

	const FManifestStoreSourceC2PA Source{
		.Bytes = InParentArchive,
		.MediaType = Keys::Standard::ManifestStoreMimeType,
		// An archive is bound to an empty asset and signed with a generated self-signed certificate, so verifying it
		// would fail the read rather than tell anybody anything.
		.bVerify = false };

	const TSharedPtr<FJsonObject> Store = WorkingStoreUtils::ReadStore(Source);
	if (!Store)
	{
		return FReadManifestsC2PA();
	}

	// Returned with the placeholder still in it. Dropping it is a separate step because what it says has to be read first,
	// and doing both here once let the read run against indices the drop had already invalidated.
	return ReadManifests::BuildManifests(Store, Source);
}

/**
 * @return The label of the version the recorded manifest continues, which the archive's own claim names as its parent.
 *
 * The placeholder is the only thing that says which of the manifests in the archive is the newest, so this has to run
 * while it is still there.
 */
static FString FindParentOfRecorded(const FReadManifestsC2PA& InChainWithPlaceholder)
{
	if (!InChainWithPlaceholder.Labels.IsValidIndex(InChainWithPlaceholder.ActiveIndex) || !InChainWithPlaceholder.Store)
	{
		return FString();
	}

	const TSharedPtr<FJsonObject>* AllManifests = nullptr;
	const TSharedPtr<FJsonObject>* Placeholder = nullptr;
	if (!InChainWithPlaceholder.Store->TryGetObjectField(TEXT("manifests"), AllManifests)
		|| !(*AllManifests)->TryGetObjectField(InChainWithPlaceholder.Labels[InChainWithPlaceholder.ActiveIndex], Placeholder))
	{
		return FString();
	}

	return ReadManifests::FindParentManifestLabel(**Placeholder);
}

/** @return Where the manifest at InOldIndex sits once the one at InDroppedIndex is gone, or INDEX_NONE if it was it. */
static int32 ShiftPastDropped(int32 InOldIndex, int32 InDroppedIndex)
{
	if (InOldIndex == INDEX_NONE || InOldIndex == InDroppedIndex)
	{
		return INDEX_NONE;
	}

	return InOldIndex < InDroppedIndex ? InOldIndex : InOldIndex - 1;
}

/**
 * Removes the archive's own placeholder claim, leaving every parent link pointing where it did.
 *
 * The links have to move with the entries rather than be shifted by a fixed amount afterwards: a manifest whose parent
 * sat after the placeholder would otherwise end up naming its neighbour.
 */
static void DropPlaceholderClaim(FReadManifestsC2PA& InOutChain)
{
	const int32 Dropped = InOutChain.ActiveIndex;
	if (!InOutChain.Labels.IsValidIndex(Dropped))
	{
		return;
	}

	for (int32& ParentIndex : InOutChain.ParentIndices)
	{
		ParentIndex = ShiftPastDropped(ParentIndex, Dropped);
	}

	InOutChain.GenericReaders.RemoveAt(Dropped);
	InOutChain.UnrealReaders.RemoveAt(Dropped);
	InOutChain.Labels.RemoveAt(Dropped);
	InOutChain.ParentIndices.RemoveAt(Dropped);

	// Nothing in the chain is current any more: the version that is has not been signed and is not in here.
	InOutChain.ActiveIndex = INDEX_NONE;
}
#endif // WITH_C2PA
}

namespace UE::ProvenanceC2PA
{
FWorkingStoreReaderC2PA::FWorkingStoreReaderC2PA(FAssetDataC2PA& InAssetData, TAttribute<FEngineIdentitySettings> InEngineIdentitySettings)
	: FManifestStoreReaderC2PA(FReadManifestsC2PA())
	, AssetData(InAssetData)
	, EngineIdentitySettings(MoveTemp(InEngineIdentitySettings))
{
}

void FWorkingStoreReaderC2PA::RefreshManifests() const
{
	const int32 ActionCount = AssetData.History.Actions.Num();
	const int32 ParentArchiveSize = AssetData.ParentIngredientArchive.Num();
	if (ActionCount == ReadActionCount && ParentArchiveSize == ReadParentArchiveSize)
	{
		return;
	}

	ReadActionCount = ActionCount;
	ReadParentArchiveSize = ParentArchiveSize;

	const bool bHasParent = !AssetData.ParentIngredientArchive.IsEmpty();

#if WITH_C2PA
	// Three steps, and the order is load-bearing: the placeholder claim is the only thing that says which manifest in the
	// archive is the newest, so it is read before it is dropped.
	FReadManifestsC2PA Chain = WorkingStoreReaderDetail::ReadChain(AssetData.ParentIngredientArchive);
	const FString ParentLabel = WorkingStoreReaderDetail::FindParentOfRecorded(Chain);
	WorkingStoreReaderDetail::DropPlaceholderClaim(Chain);
#else
	FReadManifestsC2PA Chain;
	const FString ParentLabel;
	UE_LOGF(LogProvenanceC2PA, Verbose, "This build has no C2PA library, so the versions behind this one cannot be read.");
#endif

	// Replaced wholesale, which invalidates every pointer already handed out. That is the documented contract: keeping the
	// old readers alive as well would mean holding on to every version of the history the asset has ever had.
	FReadManifestsC2PA Built;

	// The version being recorded goes first, so it holds a stable index whatever the chain behind it turns out to be. It
	// is also the active one by definition - the whole difference between reading an asset and reading a file.
	Built.GenericReaders.Add(MakeUnique<FHistoryGenericReaderC2PA>(AssetData.History, bHasParent));
	Built.UnrealReaders.Add(MakeUnique<FHistoryUnrealReaderC2PA>(AssetData.History, bHasParent, EngineIdentitySettings));

	// No label: a manifest is given one when a claim is built for it, and nothing has been built for this one.
	Built.Labels.Add(FString());
	Built.ParentIndices.Add(INDEX_NONE);
	Built.ActiveIndex = 0;

	Built.Store = MoveTemp(Chain.Store);
	for (int32 Index = 0; Index < Chain.GenericReaders.Num(); ++Index)
	{
		Built.GenericReaders.Add(MoveTemp(Chain.GenericReaders[Index]));
		Built.UnrealReaders.Add(MoveTemp(Chain.UnrealReaders[Index]));
		Built.Labels.Add(Chain.Labels[Index]);

		// Shifted by the one inserted in front. The links were already corrected for the dropped placeholder, so this is
		// the only adjustment left.
		Built.ParentIndices.Add(Chain.ParentIndices[Index] == INDEX_NONE ? INDEX_NONE : Chain.ParentIndices[Index] + 1);
	}

	// Resolved against the finished list, so it counts the version inserted in front like every other index does.
	Built.ParentIndices[0] = ReadManifests::FindManifestIndex(Built.Labels, ParentLabel);

	Manifests = MoveTemp(Built);
}
}
