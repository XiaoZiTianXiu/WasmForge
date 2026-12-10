// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Interface/Asset/IUnrealAssetProvenance.h"
#include "Provenance/Interface/Asset/UnstorableSensitiveData.h"
#include "Provenance/Data/Options/EProvenanceSaveFlags.h"
#include "Provenance/Data/ProvenanceStandardRef.h"
#include "Provenance/Errors/AttachProvenanceError.h"
#include "Provenance/Errors/FindProvenanceDataError.h"
#include "Provenance/Errors/RemoveProvenanceError.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

class UObject;

namespace UE::AssetProvenance
{
/**
 * Where an asset's provenance data comes from, and the reason there is only ever one copy of it.
 *
 * **This is the API to reach for.** Everything that reads or records provenance goes through here, which is what makes
 * "two editor systems each edited the asset and the second save discarded the first" impossible rather than merely
 * unlikely: both are handed the same IUnrealAssetProvenance, and only one of them can hold an edit scope at a time.
 *
 * Instances are kept for as long as the asset is loaded and are dropped when it goes away. A caller still holding one
 * afterwards is told IsStale rather than left with a dangling pointer.
 *
 * @see IAssetProvenanceModule::GetProvenanceAccess.
 */
class IUnrealAssetProvenanceManager
{
public:

	/**
	 * Finds the provenance data an asset carries, loading it the first time and handing out the same instance after that.
	 *
	 * The first load also reconciles the asset's recorded path against where it actually is - a rename that happened
	 * while the asset was unloaded is caught here rather than never. Recorded straight into the manifest without
	 * dirtying the package, so reading an asset's provenance never has a side effect worth noticing.
	 *
	 * @param InAsset The asset to read from.
	 * @return The asset's provenance, or NoProvenance for one carrying none - so holding one of these means the asset
	 * has provenance data, and nothing on it has to answer for the case where it does not. Returns OwnedByAnotherObject
	 * when some other object in the same package is the one carrying it.
	 */
	virtual TValueOrError<TSharedRef<IUnrealAssetProvenance>, FFindProvenanceError> FindProvenance(UObject& InAsset) = 0;

	/**
	 * Takes ownership of provenance data the caller already holds and binds it to an asset.
	 *
	 * For data freshly started by IProvenanceStandard::CreateNew or read out of an imported file by ImportEmbedded.
	 * Writes it onto the asset straight away rather than waiting for an edit to close, because until it is written the
	 * asset has no provenance for anything else to find.
	 *
	 * @param InAsset The asset the data describes and will be stored on. Must implement IInterface_AssetUserData.
	 * @param InStandard The standard that produced InProvenance. Its identifier is the key the payload is stored under,
	 * and the data itself does not know which standard registered it.
	 * @param InProvenance The data. Consumed whether or not this succeeds.
	 * @param InFlags What happens to the asset's package. Saved by default: an asset that has just been given its history
	 * and not written keeps it only until the editor closes.
	 * @return The asset's provenance, ready to read and edit, or why the data could not be bound to it.
	 */
	virtual TValueOrError<TSharedRef<IUnrealAssetProvenance>, FAttachProvenanceError> AttachToUObject(
		UObject& InAsset,
		const FProvenanceStandardRef& InStandard,
		TUniquePtr<IDataProvenance> InProvenance,
		EProvenanceSaveFlags InFlags = EProvenanceSaveFlags::SavePackage
		) = 0;

	/**
	 * Removes the provenance data an asset carries. Instances handed out for it report IsStale afterwards.
	 *
	 * Succeeds when nothing in the asset's package carries provenance. Returns EditInProgress during an edit scope, and
	 * OwnedByAnotherObject when another object in the package carries it.
	 *
	 * @param InAsset The asset to remove the data from.
	 * @param InFlags What happens to the asset's package once the data is removed.
	 * @return Nothing, or why the data could not be removed.
	 */
	virtual TValueOrError<void, FRemoveProvenanceError> RemoveProvenance(UObject& InAsset, EProvenanceSaveFlags InFlags) = 0;

	/** Broadcast for every asset-level signing call whose sensitive data had nowhere to be stored, whether it failed or signed without it. */
	virtual FOnUnstorableSensitiveData& OnSensitiveDataUnstorable() = 0;

	virtual ~IUnrealAssetProvenanceManager() = default;
};
}
