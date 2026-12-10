// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "C2pa/Format/EIngredientRelationshipC2PA.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "EIngredientSourceC2PA.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/Unreal/ICapturedIngredient.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"
#include "Provenance/Errors/AddIngredientError.h"
#include "Provenance/Interface/Write/IActionBuilder.h"
#include "Provenance/Utils/ActionMetaDataBuilder.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/ValueOrError.h"

class IFileHandle;

namespace UE::AssetProvenance { struct FIngredientFile; }

namespace UE::ProvenanceC2PA
{
/** One ingredient a caller named, held until the action naming it is recorded. */
struct FPendingIngredientC2PA
{
	/** Which of the two fields below holds the content, the other being unset. */
	EIngredientSourceC2PA Source = EIngredientSourceC2PA::CapturedAsset;

	/**
	 * The other asset's captured provenance data, as the caller handed it over. Null for a file.
	 *
	 * Already an archive, so capturing it costs nothing further: what CaptureAsIngredient hands out is the single-ingredient
	 * archive describing the version it signed.
	 */
	TSharedPtr<AssetProvenance::ICapturedIngredient> Captured;

	/**
	 * The file holding the ingredient's content, or null for a captured asset.
	 *
	 * Not read until the action is recorded, which is why the caller is told to keep it open past the callback naming it.
	 */
	IFileHandle* ContentFile = nullptr;

	/** What ContentFile holds. Empty for a captured asset, whose archive says what it is. */
	FString Format;

	/** What to record. */
	AssetProvenance::FUnrealIngredientData Data;

	/** Keys of Data.CustomData the caller marked sensitive. */
	TSet<FString> SensitiveCustomDataIds;
};

/**
 * Collects an action and the ingredients it names, while the caller's callback runs.
 *
 * Nothing is recorded here. Every ingredient is checked and held, so that a callback which cannot be satisfied leaves the
 * history exactly as it was rather than half-describing an action.
 *
 * Lives on the stack for the length of one call. @see FManifestBuilderC2PA, which is what creates one.
 */
class FActionBuilderC2PA : public AssetProvenance::TActionMetaDataBuilder<AssetProvenance::IActionBuilder>, public FNoncopyable
{
public:

	/**
	 * @param InHistory What has already been recorded, for checking an identifier against. Must outlive this object.
	 *
	 * The history rather than a manifest read back out of a store, which is the point of the whole arrangement: an
	 * identifier is unique or not against data already in hand, with no round trip and nothing to heal. Bytes are the
	 * exception: provenance data captured from another asset is read here, because only reading it says whether anything
	 * can be recorded from it. @see c2pa.validateCapturedIngredients
	 */
	explicit FActionBuilderC2PA(const FManifestHistory& InHistory)
		: History(InHistory)
	{}

	~FActionBuilderC2PA();

	virtual TValueOrError<void, AssetProvenance::FAddIngredientError> AddIngredient(
		const TSharedRef<AssetProvenance::ICapturedIngredient>& InCaptured,
		const AssetProvenance::FIngredientArgs& InIngredient
		) override;

	virtual TValueOrError<void, AssetProvenance::FAddIngredientError> AddIngredientFromFile(
		const AssetProvenance::FIngredientFile& InFile,
		const AssetProvenance::FIngredientArgs& InIngredient
		) override;

	virtual TValueOrError<void, AssetProvenance::FAddIngredientError> AddExistingIngredient(const FString& InId) override;

	/** The ingredients that still have to be captured into the history, in the order the caller named them. */
	TConstArrayView<FPendingIngredientC2PA> GetPendingIngredients() const
	{
		return PendingIngredients;
	}

	/** Every identifier the action names, newly recorded and reused alike. Empty means the action names nothing. */
	TConstArrayView<FString> GetIngredientIds() const
	{
		return IngredientIds;
	}

private:

	const FManifestHistory& History;

	/**
	 * Reads captured provenance data back to check it, built on the first ingredient that needs it and null until then.
	 *
	 * Its own context rather than the one recording uses, which verifies: an archive is bound to an empty asset and signed
	 * with a generated certificate, so a verifying context fails the read. @see C2paContextUtils::CreateWorkingStoreReadContext
	 */
	C2paFFI::C2paContext* ReadContext = nullptr;

	TArray<FPendingIngredientC2PA> PendingIngredients;

	TArray<FString> IngredientIds;
};

/**
 * Captures every ingredient InActionBuilder collected into InOutHistory, so the action about to be recorded can name them.
 *
 * This is where the library is touched, and the only place recording touches it at all. An ingredient describes bytes,
 * and the library learns everything it knows about those bytes when it reads them - so they have to be read now, while
 * they still exist, and what comes back is an archive that waits until signing.
 *
 * A captured asset needs no work: what CaptureAsIngredient hands out is already an ingredient archive.
 *
 * @param InRelationship What the action naming these means by them. Restated when the manifest is built, so this only
 * decides what the archive itself records.
 * @return Whether every ingredient was captured. The reason for a failure is already logged, and InOutHistory is left
 * without any of them rather than with some.
 */
bool CapturePendingIngredients(
	C2paFFI::C2paContext& InContext,
	const FActionBuilderC2PA& InActionBuilder,
	EIngredientRelationshipC2PA InRelationship,
	FManifestHistory& InOutHistory);
}

#endif // WITH_C2PA
