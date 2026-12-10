// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Options/EProvenanceSaveFlags.h"
#include "Provenance/Data/Options/SignAndEmbedCustomOptions.h"
#include "Provenance/Data/Sensitive/SensitiveDataPolicy.h"
#include "Provenance/Data/Reports/SignAndEmbedReport.h"
#include "Provenance/Errors/FindProvenanceDataError.h"
#include "Provenance/Errors/SignUnrealAssetError.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"

class UObject;

// TODO DP: We still want to handle writing the provenance data to a file of its own once the manifests grow too large to
// sit inside the .uasset.
/**
 * The provenance payload's round trip through an asset's user data.
 *
 * Private because reading and writing the payload is not something to do at will: everything here works on one
 * IDataProvenance instance among possibly several, which is the thing FUnrealAssetProvenanceManager exists to prevent.
 * Reach for IUnrealAssetProvenanceManager, which owns these calls and the single instance they act on.
 */
namespace UE::AssetProvenance::UAssetProvenanceStorage
{
/** Provenance data as it came off an asset, along with which standard read it. */
struct FLoadedProvenance
{
	/** The ID that the standard was registered with in IAssetProvenanceModule, and the key the payload is stored under. */
	FName Identifier;

	TUniquePtr<IDataProvenance> Provenance;
};

/**
 * Reads whatever provenance data an asset carries.
 *
 * Reads InAsset's own user data only. Whether InAsset is the object in its package allowed to carry provenance data is
 * FUnrealAssetProvenanceManager's to decide before calling this.
 *
 * @warning Does not currently handle multiple provenance standards. Simply returns the first found.
 * @return The data and the standard that read it, or why there is none.
 */
TValueOrError<FLoadedProvenance, FFindProvenanceError> LoadProvenanceFromAsset(UObject& InAsset);

/**
 * Tells InProvenance which asset it belongs to, so that a manifest made from it names the asset rather than only
 * binding to bytes.
 *
 * Done wherever the asset and its provenance data are both in hand, rather than once at import, because the answer can
 * change: an asset is renamed or moved, or was never told in the first place because the working store was captured
 * from the imported file before there was a UObject to name. What a signature carries is whatever was last recorded, so
 * an asset renamed since has to be told again or the manifest states the name it used to have.
 *
 * Records into the standard's own builder rather than through anything watching for changes, so it never turns a read
 * into something that dirties a package. What it writes therefore lives in memory until somebody saves for a reason of
 * their own - which is fine, because the next load records it again.
 *
 * Whether that amounts to a change, and whether the change is one worth recording as an action, is not decided here -
 * the manifest knows what it already says and this does not. @see IManifestBuilder::UpdateUnrealAssetInfo.
 *
 * A failure is not worth failing the caller over: the manifest is still worth saving and still worth signing, it just
 * does not say which asset it is about. The reason is already logged.
 */
void RecordAssetPath(UObject& InAsset, IDataProvenance& InProvenance);

/**
 * Writes provenance data onto an asset, replacing whatever it carried for that standard.
 *
 * Marks the package dirty but does not transact: an undo that reverted the payload would put the asset out of step with
 * the instance FUnrealAssetProvenanceManager is holding, and a record of what happened is not something to take back anyway.
 *
 * @param InAsset The asset to attach the data to. Usually the primary UObject in a package. Must implement IInterface_AssetUserData.
 * @param InStandardIdentifier Which standard produced InProvenance, which is the key the payload is stored under.
 * @param InFlags Whether to write the package to disk as well. Without it the package is only marked dirty.
 * @return Whether the data was successfully attached, and saved if that was asked for.
 */
bool SaveProvenanceToAsset(
	UObject& InAsset,
	FName InStandardIdentifier,
	IDataProvenance& InProvenance,
	EProvenanceSaveFlags InFlags
	);

/**
 * Removes the provenance payloads an asset carries, for every standard.
 *
 * Marks the package dirty if anything was removed, and does not transact, on the same terms as SaveProvenanceToAsset.
 * An asset carrying none is left untouched.
 *
 * @param InFlags Whether to write the package to disk as well. Ignored when there was nothing to remove.
 * @return Whether the asset no longer carries provenance data, and was saved if that was asked for.
 */
bool RemoveProvenanceFromAsset(UObject& InAsset, EProvenanceSaveFlags InFlags);

/**
 * Signs a manifest binding InAsset's provenance data to InAsset's own package, and leaves it in that package.
 *
 * Unlike SaveProvenanceToAsset, what ends up on the asset is signed and bound to the very bytes it sits in, so a reader
 * handed nothing but the .uasset can tell whether it has been altered since. The asset stays editable afterwards: a
 * fresh work-in-progress manifest is started that continues from the one just signed.
 *
 * The package is written twice: once with room set aside for the data, and once with the data patched into that room.
 * Do not save it again afterwards - a save rewrites the reserved bytes and the manifest ends up describing a package
 * that no longer exists. A failure leaves the package as it was.
 *
 * @param InAsset The asset to sign. Must be the asset InProvenance was read from, and must implement IInterface_AssetUserData.
 * @param InStandardIdentifier Which standard produced InProvenance, which is the key the payload is stored under.
 * @param InProvenance The data to sign and store. Something must have been recorded into it, or there is nothing a new
 * manifest would say and NothingToSign comes back.
 * @param InSensitiveData Sign args in it must have been collected after RecordAssetPath, which this calls again: a move
 * recorded in between makes the collection stale.
 * @param InBeforeCommit Called once the signed package has been checked, just before it replaces the .uasset. Returning
 * false leaves the package as it was and fails with SensitiveDataStoreFailed.
 * @return What the signature cost, or why the package does not carry one.
 */
TValueOrError<FSignAndEmbedReport, FSignUnrealAssetError> SignProvenanceIntoAsset(
	UObject& InAsset,
	FName InStandardIdentifier,
	IDataProvenance& InProvenance,
	const FSensitiveDataPolicy& InSensitiveData,
	const FSignAndEmbedCustomOptions& InOptions,
	TFunction<bool()> InBeforeCommit = {}
	);
}
