// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Provenance/Interface/Asset/IUnrealAssetEditScope.h"
#include "Provenance/Data/Options/ECaptureAsIngredientFlags.h"
#include "Provenance/Data/Options/EProvenanceEditScopeFlags.h"
#include "Provenance/Data/Options/UnrealAssetSignToSidecarOptions.h"
#include "Provenance/Data/Unreal/ICapturedIngredient.h"
#include "Provenance/Errors/CaptureAsIngredientUnrealAssetError.h"
#include "Provenance/Errors/SignAndEmbedUnrealAssetError.h"
#include "Provenance/Errors/SignToSidecarUnrealAssetError.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"

class IFileHandle;

namespace UE::AssetProvenance
{
class IProvenanceReader;
class ISensitiveDataRetriever;
class IUnrealManifestReader;

/**
 * One asset's provenance data, shared by everyone who asks for it.
 *
 * There is exactly one instance per .uasset for as long as anybody holds it. Reading it shows what every editor
 * system has recorded so far. Changing it requires the one edit scope TryBeginEdit hands out, so two systems can
 * not load separate copies and overwrite each other on save.
 *
 * Reading needs no edit scope and dirties nothing. 
 * @see IUnrealAssetProvenanceManager, which is where one of these comes from.
 */
class IUnrealAssetProvenance
{
public:

	/** @return Which standard reads and writes this data, as it was registered with IAssetProvenanceModule. */
	virtual FName GetStandardIdentifier() const = 0;

	/** @return Every version of the asset its provenance describes, including the one still being built. */
	virtual const IProvenanceReader& GetReader() const = 0;

	/**
	 * @return The manifest the user's edits are being recorded into, or null if this asset carries none.
	 *
	 * A shortcut to the same manifest GetReader() reports as active. It stays valid only until the provenance data
	 * next changes - and because this instance is shared, another system's edit counts too. Call it again after
	 * anything that could have recorded something. That call is cheap, so don't hold on to the result instead.
	 */
	virtual const IUnrealManifestReader* ReadWorkingManifest() const = 0;

	/**
	 * @return Whether the manifest holds changes no signature covers yet. That is what stops this asset being
	 * referenced as another asset's ingredient. @see CaptureAsIngredient, which offers to clear it.
	 */
	virtual bool HasUnsignedChanges() const = 0;

	/**
	 * Turns this asset into something another asset can record as an ingredient of itself.
	 *
	 * **Signs and saves this asset's package** when it holds unsigned changes, if InFlags allows it (the default).
	 * A reference is a digest of one version, so a version still being edited cannot be referenced at all. When
	 * signing makes that possible, the caller who asked for the reference is told about it at Log level.
	 *
	 * Returns EditInProgress during an edit scope.
	 *
	 * When it signs first, sensitive provenance data is stored first, as for IUnrealAssetEditScope::SignAsset: this can
	 * block for each request up to the project's StorageTimeoutSeconds, and the sensitive-data error codes come from there.
	 *
	 * @param InFlags Whether signing is allowed. Without it, an asset holding unsigned changes is refused instead.
	 * @return The captured version, to hand to IActionBuilder::AddIngredient, or why there is nothing to capture.
	 */
	virtual TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientUnrealAssetError> CaptureAsIngredient(
		ECaptureAsIngredientFlags InFlags = ECaptureAsIngredientFlags::Default
		) = 0;

	/**
	 * Signs the work-in-progress manifest and writes InSourceFile's content with it embedded to InDestinationFile.
	 *
	 * For exporting to a format that supports embedding - .png, .jpeg, .mp4, etc.
	 * Reads this asset's provenance rather than changing it. That's why it needs no edit scope.
	 *
	 * Sensitive provenance data is stored first. With a storage service, this blocks for each request up to the
	 * project's StorageTimeoutSeconds, and fails with SensitiveDataStoreFailed when the service fails or does not answer
	 * in time. Without a configured service, the UnstorableSensitiveData setting decides whether the data is left out or
	 * the call fails with SensitiveDataNotStorable. A configured service that is not registered fails with
	 * SensitiveDataServiceNotRegistered. Nothing is written to InDestinationFile unless signing succeeds.
	 *
	 * @param InSourceFile The exported content, without provenance data. Read from its current position.
	 * @param InDestinationFile Receives that content with the signed manifest in it. Must be readable, writable, seekable.
	 * @param InFormat MIME type or file extension of the content, e.g. "image/png" or "png".
	 */
	virtual TValueOrError<void, FSignAndEmbedUnrealAssetError> SignAndEmbedTo(
		IFileHandle& InSourceFile,
		IFileHandle& InDestinationFile,
		FStringView InFormat
		) = 0;

	/**
	 * Signs the work-in-progress manifest against InContentFile and writes the manifest to OutSidecarFile.
	 *
	 * For exporting to a format that cannot or must not carry the manifest itself. Never rolls forward: reads this
	 * asset's provenance rather than changing it, so it needs no edit scope of its own.
	 *
	 * Returns EditInProgress during an edit scope, whose changes may not all be recorded yet.
	 *
	 * Sensitive provenance data is stored first. With a storage service, this blocks for each request up to the
	 * project's StorageTimeoutSeconds, and fails with SensitiveDataStoreFailed when the service fails or does not answer
	 * in time. Without a configured service, the UnstorableSensitiveData setting decides whether the data is left out or
	 * the call fails with SensitiveDataNotStorable. A configured service that is not registered fails with
	 * SensitiveDataServiceNotRegistered. Nothing is written to OutSidecarFile unless signing succeeds.
	 *
	 * @param InContentFile The exported content. Read in full from the start, and not modified.
	 * @param OutSidecarFile Receives the signed manifest. @see IProvenanceStandard::GetSidecarInfo for how to name it.
	 * @param InFormat MIME type or file extension of the content, e.g. "image/png" or "png".
	 */
	virtual TValueOrError<void, FSignToSidecarUnrealAssetError> SignToSidecar(
		IFileHandle& InContentFile, IFileHandle& OutSidecarFile, FStringView InFormat, const FUnrealAssetSignToSidecarOptions& InOptions = {}
		) = 0;

	/**
	 * Takes the exclusive right to change this asset's provenance data.
	 *
	 * @param InFlags What happens to the asset's package when the scope closes having recorded something. 
	 * @return The edit, or null if one is already open or this asset is gone. 
	 * @see HasActiveEditScope and IsStale.
	 */
	virtual FUnrealAssetEditScopePtr TryBeginEdit(EProvenanceEditScopeFlags InFlags = EProvenanceEditScopeFlags::None) = 0;

	/** @return Whether somebody is already editing this asset's provenance. */
	virtual bool HasActiveEditScope() const = 0;

	/**
	 * @return Whether the asset this describes is gone - deleted, or its package reloaded out from under it.
	 * Reading still works, and reports what the asset had when it was last seen. TryBeginEdit refuses.
	 */
	virtual bool IsStale() const = 0;

	/**
	 * Retrieves sensitive data that the asset level signed: SignAsset, SignAndEmbedTo, SignToSidecar. For a manifest signed
	 * otherwise, e.g. through IDataProvenance directly with context data of its own, every request fails with
	 * InvalidContextData; whoever signed it reads its context data back through ISensitiveManifestDataExchange.
	 *
	 * Owned by this provenance; do not keep the reference. It is valid until the provenance is signed, reloaded or destroyed,
	 * whichever comes first. Futures still pending then complete with ManifestExpired.
	 * @param InManifestIndex As used by IProvenanceReader. Must be valid.
	 */
	virtual ISensitiveDataRetriever& GetSensitiveDataRetriever(int32 InManifestIndex) = 0;

	virtual ~IUnrealAssetProvenance() = default;
};
}
