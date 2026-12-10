// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Provenance/Data/Options/SignAndEmbedCustomOptions.h"
#include "Provenance/Data/Options/SignAndEmbedToOptions.h"
#include "Provenance/Data/Options/SignToSidecarOptions.h"
#include "Provenance/Data/Reports/SignAndEmbedReport.h"
#include "Provenance/Data/Sensitive/SensitiveDataCollection.h"
#include "Provenance/Data/Sensitive/SensitiveDataPolicy.h"
#include "Provenance/Data/Unreal/ICapturedIngredient.h"
#include "Provenance/Errors/CaptureAsIngredientError.h"
#include "Provenance/Errors/SignAndEmbedError.h"
#include "Provenance/Errors/SignToSidecarError.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

class FArchive;
class IFileHandle;

namespace UE::AssetProvenance
{
class IUnrealManifestReader;
class IProvenanceReader;
class IManifestBuilder;
class IProvenanceEmbedder;
class ISensitiveDataCollector;
class ISensitivityAnalyzer;

/**
 * Allows interaction with provenance data stored alongside an uasset.
 * 
 * A content file's provenance data is split into manifests: a manifest corresponds to a version of content and lists the actions performed to produce that version; 
 * it is usually cryptographically signed. What a "version" corresponds to isn't globally enforced. 
 * 
 * For the lifetime of the asset in Unreal, there is a single work-in-progress manifest that we append the user's edit actions to.
 * It contains the history of all edits the user makes and can span many user sessions.
 *
 * Read() reports that manifest along with every version behind it, and names which of them is the one still being built.
 * An asset imported from a file that carried provenance has several; one created in Unreal has only the work in progress;
 * one whose import captured nothing has none at all.
 * 
 * Certain actions requires merging the actions into a manifest, which is appended to the provenance data. Such actions include:
 * - the user chooses to export the .uasset (e.g. a UTexture2D asset to a png).
 * - changes have been made to .uasset A and .uasset B wants to use A as ingredient.
 *
 * On data created by a standard from IAssetProvenanceModule, the signing functions may first set up default signing.
 * Setup only runs on the game thread: off it, they ensure and use the current settings.
 *
 * @see ISigningSetupWorkflow
 */
class IDataProvenance
{
public:
	
	/**
	 * @return Object to use for reading every version of this asset its provenance describes - those it arrived with,
	 * those Unreal has signed, and the one currently being built.
	 */
	virtual const IProvenanceReader& Read() const = 0;

	/** @return Object to use to append actions that the user has performed inside Unreal Engine on this asset. */
	virtual IManifestBuilder& EditWorkingManifest() = 0;

	/**
	 * @return The manifest the user's edits are being recorded into, or null if this asset carries no provenance data to
	 * record them in.
	 *
	 * The same manifest Read() reports as active, reached the short way. A pointer rather than a reference because an
	 * asset need not have one: nothing was captured when it was imported, so there is no manifest to read.
	 *
	 * Valid only until the asset's provenance is next written, like anything Read() hands out. Call it again after an
	 * edit rather than holding on to it; doing so is cheap.
	 */
	ASSETPROVENANCE_API const IUnrealManifestReader* ReadWorkingManifest() const;

	/** Saves any changes you may have made (@see EditWorkingManifest). The data be loaded using IProvenanceStandard::LoadProvenanceData again. */
	virtual void Save(FArchive& OutProvenanceArchive) = 0;
	
	/**
	 * Converts this asset into an ingredient that you can reference from another asset A to indicate that A is composed of this asset.
	 *
	 * The bytes are meaningful only to the standard that produced them, so they belong in a manifest built by that same standard.
	 * You do not normally call this yourself: IActionBuilder::AddIngredient does it, which is what keeps a capture from being
	 * used after the asset it describes has moved on.
	 *
	 * The capture owns its memory and may outlive this object.
	 *
	 * @return The ingredient, or NeedsManifest if there is no work-in-progress manifest to hand on or it holds unsigned changes.
	 */
	virtual TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientError> CaptureAsIngredient() = 0;
	/**
	 * Use to check whether anything has been recorded into the work-in-progress manifest that no signature covers yet.
	 *
	 * Such an asset cannot be used as an ingredient: what CaptureAsIngredient hands out describes the asset as it was imported,
	 * and passing that on after an edit would credit another asset with a version of this one that no longer exists. Signing is
	 * what clears it, which is why ECaptureAsIngredientFlags::SignUnsignedChanges offers to do that for you.
	 *
	 * An asset carrying no provenance data at all reports no changes. It has nothing to sign rather than something unsigned.
	 *
	 * @return True, if the manifest holds changes that have to be signed before this asset can be referenced.
	 */
	virtual bool HasUnsignedChanges() const = 0;

	/**
	 * @return Whether the working manifest holds a value that was marked sensitive while recording, or that the project
	 * settings make sensitive. CollectSensitiveInfo without an analyzer finds the same values.
	 */
	virtual bool HasSensitiveInfo() const = 0;

	/**
	 * Hands every sensitive value of the working manifest to InCollector. Signed manifests are not looked at.
	 * A value is sensitive when it was marked while recording, when the project settings make it so, or when InAnalyzer says so.
	 * Check IProvenanceStandardSigningSetup::CanSign before storing what it finds, so a signer that cannot be created does not cost an upload.
	 * @param InAnalyzer Optional. Null adds nothing to the marks and the settings.
	 * @return Pass to the signing call that follows, inside the FSensitivitySignArgs of its FSensitiveDataPolicy, or to FSensitiveDataPolicy::Drop.
	 */
	virtual FSensitiveDataCollection CollectSensitiveInfo(
		ISensitiveDataCollector& InCollector, const ISensitivityAnalyzer* InAnalyzer = nullptr
		) const = 0;

	/**
	 * Signs the work-in-progress manifest and writes InSourceFile's content, with that manifest embedded, to InDestinationFile.
	 * Use this to write into files that support embedding, such as .png, .jpeg, .mp4, etc.
	 *
	 * Source and destination are separate files because no standard supports embedding in place. Writing over the source would also
	 * destroy it if signing failed part way through, leaving a truncated file that reads as a successful export to whoever finds it.
	 *
	 * Whether InSourceFile really holds this asset's exported bytes is not checked; the caller must ensure it does, or the manifest
	 * will describe content that its hash binding does not match.
	 *
	 * With ESignManifestFlags::RollForward, InDestinationFile becomes the parent of the next version and HasUnsignedChanges
	 * is false afterwards. On failure the asset is unchanged, but InDestinationFile may already be written; delete it.
	 *
	 * @param InSourceFile The content to embed into, without provenance data. Read from its current position.
	 * @param InDestinationFile Receives InSourceFile's content with the signed manifest embedded. Must be readable, writable and seekable.
	 * @param InFormat MIME type or file extension of the content, e.g. "image/png" or "png".
	 * @param InSensitiveData What happens to the working manifest's sensitive data.
	 */
	virtual TValueOrError<void, FSignAndEmbedError> SignAndEmbedTo(
		IFileHandle& InSourceFile,
		IFileHandle& InDestinationFile,
		FStringView InFormat,
		const FSensitiveDataPolicy& InSensitiveData,
		const FSignAndEmbedToOptions& InOptions = {}
		) = 0;

	/**
	 * Signs the work-in-progress manifest against InContentFile and writes the manifest to OutSidecarFile.
	 * Use this for content that cannot or must not carry the manifest itself. InContentFile is not modified.
	 *
	 * Whether InContentFile really holds this asset's exported bytes is not checked; the caller must ensure it does.
	 *
	 * With ESignManifestFlags::RollForward, InContentFile becomes the parent of the next version and HasUnsignedChanges
	 * is false afterwards. On failure the asset is unchanged.
	 *
	 * @param InContentFile The content the manifest binds to. Read in full from the start.
	 * @param OutSidecarFile Receives the signed manifest. @see IProvenanceStandard::GetSidecarInfo for how to name it.
	 * @param InFormat MIME type or file extension of the content, e.g. "image/png" or "png".
	 * @param InSensitiveData What happens to the working manifest's sensitive data.
	 */
	virtual TValueOrError<void, FSignToSidecarError> SignToSidecar(
		IFileHandle& InContentFile,
		IFileHandle& OutSidecarFile,
		FStringView InFormat,
		const FSensitiveDataPolicy& InSensitiveData,
		const FSignToSidecarOptions& InOptions = {}
		) = 0;

	/**
	 * Signs the work-in-progress manifest against the file this asset's provenance data itself lives in, has InEmbedder
	 * store the result there, and starts a fresh work-in-progress manifest continuing from it. Always rolls forward.
	 *
	 * Unlike SignAndEmbedTo, the manifest ends up inside the very bytes it binds to - possible because InEmbedder
	 * excludes the region holding it from its own hash. Only valid once something has been recorded through
	 * EditWorkingManifest. Afterwards the asset reads as unedited again: the fresh manifest's one ingredient is the
	 * file just signed, so HasUnsignedChanges is false and the next signature continues the chain rather than
	 * restating it.
	 *
	 * Unless InOptions says otherwise, the result is read back off the host and checked, so success means the binding
	 * survived being written, not merely that it was computed correctly. Any failure leaves the host as it was.
	 *
	 * @param InEmbedder Writes into the host file. The host must be the file this asset's provenance data is stored in,
	 * or the manifest binds to content this asset is not.
	 * @param InSensitiveData What happens to the working manifest's sensitive data.
	 * @return What the signature cost, or NothingToSign if there was nothing to say. The sizes are only knowable while
	 * the signature is being written, which is why they are reported rather than left to be asked for afterwards.
	 */
	virtual TValueOrError<FSignAndEmbedReport, FSignAndEmbedError> SignAndEmbedCustom(
		IProvenanceEmbedder& InEmbedder,
		const FSensitiveDataPolicy& InSensitiveData,
		const FSignAndEmbedCustomOptions& InOptions = {}
		) = 0;

	virtual ~IDataProvenance() = default;
};
}
