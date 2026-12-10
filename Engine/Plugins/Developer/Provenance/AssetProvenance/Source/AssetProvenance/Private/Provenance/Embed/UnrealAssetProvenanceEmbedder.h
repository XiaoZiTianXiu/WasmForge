// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/Optional.h"
#include "Provenance/Embed/PackagePatch.h"
#include "Provenance/Interface/IProvenanceEmbedder.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

class IInterface_AssetUserData;
class UObject;

namespace UE::AssetProvenance
{
/**
 * Stores provenance data in the .uasset of the asset it describes, in the same asset user data the fence writes to.
 *
 * A .uasset embeds nothing by itself, so the room is made by writing a zeroed payload out, finding it again in the saved
 * file, and overwriting it in place afterwards. Two things move when it does and both are reported as regions to exclude:
 * the payload itself, and the hash the engine writes of the package into the package's own header.
 *
 * **The asset's own .uasset is not touched until the patch has been accepted.** The package is saved to a staging file
 * and the reservation is laid out, signed against and patched there; only then does the staged file replace the real one.
 * That is what makes a failure anywhere in signing leave the asset exactly as it was, rather than needing the reservation
 * unpicked and written back.
 *
 * Meant to live only for the duration of one SignAndEmbedCustom call, on the stack of whoever asked for it. The asset is
 * held weakly and revalidated before each use, rather than kept alive, so a reservation outliving the asset fails
 * safely instead of touching a destroyed object.
 */
class FUnrealAssetProvenanceEmbedder : public IProvenanceEmbedder, public FNoncopyable
{
public:

	/**
	 * @param InAsset The asset whose package hosts the data. Must implement IInterface_AssetUserData, which is only
	 * reported when a reservation is asked for.
	 * @param InStandardIdentifier Which standard's payload is being stored, the same key UAssetProvenanceStorage::SaveProvenanceToAsset uses.
	 * @param InBeforeCommit Called once the patch has been accepted, just before the staged package replaces the .uasset.
	 * Returning false discards the patch as a failed check would. @see WasCommitRefused
	 */
	FUnrealAssetProvenanceEmbedder(UObject& InAsset, FName InStandardIdentifier, TFunction<bool()> InBeforeCommit = {});

	/** Takes away a staged package that was never committed, so giving up anywhere between reserving and patching leaves no file behind. */
	virtual ~FUnrealAssetProvenanceEmbedder() override;

	//~ Begin IProvenanceEmbedder Interface
	virtual TValueOrError<FHostFileInfo, FSignAndEmbedError> ReserveProvenanceData(uint64 InRequestedSize) override;
	virtual bool PatchProvenanceData(
		TConstArrayView<uint8> InProvenanceData, TFunctionRef<bool(IFileHandle&)> InIsPatchAcceptable
		) override;
	virtual void AbandonReservation() override;
	//~ End IProvenanceEmbedder Interface

	/** @return Whether the last patch was discarded because the before-commit callback refused it. */
	bool WasCommitRefused() const { return bCommitRefused; }

	/**
	 * Checks that InAsset's package can host provenance data, and makes its file writable, checking it out of source control.
	 * Reserving does the same, so calling this first only moves those failures earlier.
	 * @return Which error signing would report, or unset. The reason for a failure is already logged.
	 */
	static TOptional<ESignAndEmbedErrorCode> PrepareHost(UObject& InAsset);

private:

	/** The asset whose package hosts the data. Weak, so a reservation outliving the asset fails instead of touching a destroyed object. */
	TWeakObjectPtr<UObject> Asset;

	/** The key of the payload in the asset's provenance user data. */
	const FName StandardIdentifier;

	/** Called just before the staged package replaces the .uasset. Returning false discards the patch. Optional. */
	const TFunction<bool()> BeforeCommit;

	/** Set when BeforeCommit refused the last patch. */
	bool bCommitRefused = false;

	/** Where Asset's package is on disk. Empty when it has none, which makes it unable to host anything. */
	const FString PackagePath;

	/** Where the package is saved while it is being signed against. Empty when no staged package is waiting to be committed. */
	FString StagingPath;

	/** What the asset carried before the first reservation, so abandoning can put it back. Unset until the first reservation. */
	TOptional<TArray<uint8>> PreviousPayload;

	/** Whether the package already had unsaved changes before the first reservation. Only meaningful while PreviousPayload is set. */
	bool bWasPackageDirty = false;

	/** Written into the front of the reservation so it can be found again in the saved package. */
	TArray<uint8> Marker;

	/** Where the reservation and the engine's hash ended up. Invalid when no reservation is waiting to be patched. */
	FPackageRegions Regions;

	/**
	 * Writes a zeroed, marked payload into the asset's user data for InRequestedSize bytes, and saves the package to a
	 * staging file so the write reaches disk without the real .uasset being touched.
	 *
	 * @return Which error to report, or unset on success. The reason for a failure is already logged.
	 */
	TOptional<ESignAndEmbedErrorCode> WriteZeroedPayloadAndStagePackage(IInterface_AssetUserData& InUserDataOwner, uint64 InRequestedSize);

	/**
	 * Reloads the staged package, locates the reservation and the engine's hash inside it, and opens it for reading.
	 *
	 * @return The host file, or unset on error. The reason for a failure is already logged.
	 */
	TOptional<FHostFileInfo> LocateReservedRegions(uint64 InRequestedSize);

	/**
	 * Makes the staged package the asset's real one, and brings the payload held in memory in line with it.
	 *
	 * @return Whether the .uasset now holds InProvenanceData. The reason for a failure is already logged.
	 */
	bool CommitStagedPackage(TConstArrayView<uint8> InProvenanceData);

	/** Takes away the staged package, if there is one. Leaves the asset in memory alone. */
	void DiscardStagedPackage();
};
}
