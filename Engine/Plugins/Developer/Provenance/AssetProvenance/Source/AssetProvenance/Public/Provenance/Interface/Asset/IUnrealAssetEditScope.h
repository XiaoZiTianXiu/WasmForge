// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Options/SignUnrealAssetOptions.h"
#include "Provenance/Data/Reports/SignAndEmbedReport.h"
#include "Provenance/Errors/RecordThumbnailError.h"
#include "Provenance/Errors/SignUnrealAssetError.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance
{
class IManifestBuilder;

/**
 * The right to change one asset's provenance data, for as long as this object lives, and the write back to the asset
 * when it stops.
 *
 * Only one of these exists per asset at a time, which is what stops two editor systems each recording into their own
 * copy and the second one to write winning. @see IUnrealAssetProvenance::TryBeginEdit, which is the only way to get one.
 *
 * Not thread safe, and not meant to be held: open one where the work happens, do the work, let it close. Holding one
 * blocks everything else from recording anything about the asset, including the capture that lets another asset name
 * it as an ingredient.
 */
class IUnrealAssetEditScope
{
public:

	/**
	 * @return The manifest to append what the user did to.
	 *
	 * Recording through this is what makes the scope write back when it closes. Reading does not, which is why reading
	 * goes through IUnrealAssetProvenance and needs no scope at all.
	 */
	virtual IManifestBuilder& EditWorkingManifest() = 0;

	/**
	 * Records what the asset looks like, so a viewer shows it rather than a blank tile.
	 *
	 * Uses the thumbnail Unreal already holds and does not render one to fill a gap, so an asset nobody has looked at in
	 * the content browser comes back as NoThumbnail - an ordinary state rather than a fault.
	 *
	 * **Nothing else records one.** Signing does not do this for you: a manifest says what the tool doing the work chose
	 * to say, and what the asset looks like is a choice like any other. An asset signed without this shows as a blank
	 * tile, which is a legitimate outcome rather than a gap to be filled in behind the caller's back.
	 *
	 * **Record it before signing rather than after.** Signing writes the package, and writing the package regenerates
	 * Unreal's cached thumbnail, so a thumbnail read afterwards is of the asset as it was left rather than as it was
	 * signed. Recorded here it is held as bytes and the signature carries them.
	 *
	 * Comes back as Disabled where the project has turned thumbnails off, in which case nothing is recorded and nothing
	 * a caller does will change that. @see FProvenanceThumbnailSettings.
	 */
	virtual TValueOrError<void, FRecordThumbnailError> RecordThumbnail() = 0;

	/**
	 * Signs the work-in-progress manifest against the asset's own package and leaves it in there, bound to the very bytes
	 * it sits in - so a reader handed nothing but the .uasset can tell whether it has been altered since.
	 *
	 * **Writes the package, twice**: once with room set aside for the manifest, once with the manifest patched into that
	 * room. Everything recorded through this scope is persisted as part of that, so closing afterwards does nothing -
	 * saving the package again would rewrite the reserved bytes and leave the manifest describing a package that no
	 * longer exists. EProvenanceEditScopeFlags::SavePackageOnClose therefore has no effect after this, unless something
	 * is recorded once it returns: that data is newer than what was signed, so closing saves it and the signature goes.
	 *
	 * The asset stays editable: a fresh work-in-progress manifest is started that continues from the one just signed, so
	 * HasUnsignedChanges reads false again and the next signature extends the chain rather than restating it.
	 *
	 * Only valid once something has been recorded. Signing an untouched manifest would cost a signature to say nothing,
	 * and comes back as NothingToSign.
	 *
	 * Sensitive provenance data is stored first. With a storage service, this blocks for each request up to the
	 * project's StorageTimeoutSeconds, and fails with SensitiveDataStoreFailed when the service fails or does not answer
	 * in time. Without a configured service, the UnstorableSensitiveData setting decides whether the data is left out or
	 * the call fails with SensitiveDataNotStorable. A configured service that is not registered fails with
	 * SensitiveDataServiceNotRegistered.
	 *
	 * @return What the signature cost, or why the package does not carry one. The sizes are only knowable while the
	 * signature is being written, so a caller watching what an asset accumulates has to take them from here.
	 */
	virtual TValueOrError<FSignAndEmbedReport, FSignUnrealAssetError> SignAsset(const FSignUnrealAssetOptions& InOptions = {}) = 0;

	/**
	 * @return Whether the asset this edit belongs to is gone - deleted, or its package reloaded out from under it.
	 *
	 * Nothing recorded through this scope can be written back once this is true; the destructor already says so in
	 * the log rather than losing it silently, but a caller may want to know sooner than that.
	 */
	virtual bool IsStale() const = 0;

	virtual ~IUnrealAssetEditScope() = default;
};

/** What TryBeginEdit hands back. Null means the edit was refused; letting it go is what closes the edit. */
using FUnrealAssetEditScopePtr = TUniquePtr<IUnrealAssetEditScope>;
}
