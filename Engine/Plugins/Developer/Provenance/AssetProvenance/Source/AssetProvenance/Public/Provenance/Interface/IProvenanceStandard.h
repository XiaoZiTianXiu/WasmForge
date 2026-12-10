// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Embed/FileFormat.h"
#include "Provenance/Data/Embed/SidecarFileInfo.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Generic/AI/PromptArgs.h"
#include "Provenance/Data/Generic/SourceTypes/ECreationSourceType.h"
#include "Provenance/Interface/IContentFileProvenance.h"
#include "Provenance/Interface/IDataProvenance.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"

class FArchive;
class IFileHandle;

namespace UE::AssetProvenance
{
class IActionBuilder;
class IActionMetaDataBuilder;
class IManifestBuilder;

/**
 * A provenance standard's raw entry point: create or import a file's provenance data here. 
 * @see IUnrealAssetProvenanceManager to attach the result to a UObject; this knows nothing about UAssets.
 */
class IProvenanceStandard
{
public:

	/**
	 * Starts provenance data for an asset that was authored in Unreal rather than imported from a file.
	 *
	 * The intention is that this is called when the .uasset is created, and the result saved onto it. What comes back
	 * records that the asset was created and how, and nothing else: there is no file behind it whose provenance is being
	 * carried forward, so the manifest begins the asset's history rather than continuing anybody else's.
	 *
	 * Nothing is signed here. The asset has something unsigned to say from the moment it exists - that it was created -
	 * so it has to be signed before it can be referenced as an ingredient of anything.
	 *try
	 * Names no ingredients. What a manifest says created the asset can only be written once, so an asset assembled from
	 * other assets records each of them through IManifestBuilder::AddPlacedAction afterwards. @see CreateNewByAI, which
	 * is the one case where the inputs belong on the creation itself.
	 *
	 * @param InBuild Describes the creation. Saying nothing records that the asset was created and how, and no more.
	 * @param InSourceType How the asset came to be. Reaches the manifest as a claim, so it is worth stating accurately
	 * rather than conveniently.
	 * @return Object used to interact with the provenance data, or null if this standard could not start any, with the
	 * reason already logged.
	 */
	virtual TUniquePtr<IDataProvenance> CreateNew(
		TFunctionRef<void(IActionMetaDataBuilder&)> InBuild,
		ECreationSourceType InSourceType
		) = 0;

	/**
	 * Starts provenance data for an asset a generative model produced, along with what is disclosed about it.
	 *
	 * The same shape as CreateNew, with one difference that is the whole reason it is separate: **the inputs the model
	 * consumed belong on the creation itself**, and this is the only moment they can be recorded. A manifest states what
	 * created the asset once, as the first thing it says, so an input mentioned any later has nothing to attach to.
	 *
	 * @param InBuild Describes the creation, and names the inputs the model was given - reference images, datasets,
	 * anything that went in without ending up in the result.
	 * @param InDisclosure Which model, and how closely a person watched it. Optional: a model we cannot identify is still
	 * a model.
	 * @param InPrompt What the user asked for, recorded as an input alongside the rest. Whether it is published or stored
	 * in a backend at signing depends on its sensitivity and the project settings.
	 * @return Object used to interact with the provenance data, or null if this standard could not start any, with the
	 * reason already logged.
	 */
	virtual TUniquePtr<IDataProvenance> CreateNewByAI(
		TFunctionRef<void(IActionBuilder&)> InBuild,
		TOptional<FAIUsageDisclosure> InDisclosure = {},
		TOptional<FPromptArgs> InPrompt = {}
		) = 0;

	/**
	 * Transitional: lets call sites passing an FPrompt compile until they move to FPromptArgs. The prompt is Neutral.
	 * No default on InPrompt, so that CreateNewByAI(Build) still means the overload above.
	 */
	TUniquePtr<IDataProvenance> CreateNewByAI(
		TFunctionRef<void(IActionBuilder&)> InBuild,
		TOptional<FAIUsageDisclosure> InDisclosure,
		TOptional<FPrompt> InPrompt
		)
	{
		const TOptional<FPromptArgs> Args = InPrompt ? TOptional<FPromptArgs>(FPromptArgs(MoveTemp(*InPrompt))) : TOptional<FPromptArgs>();
		return CreateNewByAI(InBuild, MoveTemp(InDisclosure), Args);
	}

	/** @return The formats ReadEmbedded and ImportEmbedded can find embedded provenance data in. */
	virtual TArray<FFileFormat> GetFormatsSupportedForReading() const = 0;

	/**
	 * Reads the provenance data embedded in a content file (png, jpeg, etc.), without importing it.
	 *
	 * For finding out what a file says: what it was signed with, what history it carries, and what was done to produce
	 * it. **Nothing is written.** No manifest is started, no action is recorded, and the file is not converted into
	 * Unreal's representation of anything - so what comes back reports the file rather than an asset made from it.
	 *
	 * That is the whole difference from ImportEmbedded, and it is worth being deliberate about. Importing starts a version
	 * of its own with the file as its parent, so the version it reports as active is the one the import began and the one
	 * the file was signed with is behind it. Reading reports the file's own versions and nothing else.
	 *
	 * @param InContentFile A file that may have embedded provenance data. Read in full and from the start, wherever the
	 * handle happens to be, so the handle may be closed as soon as this returns.
	 * @param InFormat MIME type or file extension of InContentFile, e.g. "image/png" or "png". May be empty to ask the
	 * standard to detect it from the content. Detection is supported for reading but not everywhere else, so a file read
	 * with an empty format may still fail IContentFileProvenance::CaptureAsIngredient.
	 * @return Object used to read the file's provenance data, or null if the file carries none this standard understands.
	 */
	virtual TUniquePtr<IContentFileProvenance> ReadEmbedded(IFileHandle& InContentFile, FStringView InFormat) = 0;

	/**
	 * Looks for provenance data embedded in content file (png, jpeg, etc.).
	 *
	 * The intention is that this function is used when importing data into Unreal and to save the archive alongside the .uasset.
	 * When the user makes edits, those edits can be appended to the intermediate data and can later be exported again.
	 *
	 * Importing is a change of its own, so what comes back begins a version with the file as its parent and records that
	 * the content changed format. @see ReadEmbedded, which is the one to call to find out what a file says.
	 *
	 * @param InContentFile A file that may have embedded provenance data. Implementations read it from its current position.
	 * @param InFormat MIME type or file extension of InContentFile, e.g. "image/png" or "png". May be empty to ask the standard to
	 * detect it from the content, which not every part of a standard's import is guaranteed to manage.
	 * @return Object used to interact with the provenance data, or null if the file carries none this standard understands.
	 */
	virtual TUniquePtr<IDataProvenance> ImportEmbedded(IFileHandle& InContentFile, FStringView InFormat) = 0;

	/** @return The formats IDataProvenance::SignAndEmbedTo can embed provenance data into. */
	virtual TArray<FFileFormat> GetFormatsSupportedForEmbedding() const = 0;

	/** @return The file extension and MIME type this standard recommends for sidecar files. @see IDataProvenance::SignToSidecar */
	virtual FSidecarFileInfo GetSidecarInfo() const = 0;

	/**
	 * Reads the provenance data a sidecar file holds for a content file, without importing it.
	 *
	 * The same as ReadEmbedded, except the manifest comes from InSidecarFile rather than from inside InContentFile.
	 *
	 * @param InContentFile The content the sidecar describes. Read in full and from the start.
	 * @param InSidecarFile The sidecar, e.g. written by IDataProvenance::SignToSidecar. Read in full and from the start.
	 * @param InFormat MIME type or file extension of InContentFile, e.g. "image/png" or "png". Must not be empty: there is
	 * no embedded manifest to detect the format from.
	 * @return Object used to read the provenance data, or null if the sidecar could not be read or does not bind to
	 * InContentFile.
	 */
	virtual TUniquePtr<IContentFileProvenance> ReadSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat) = 0;

	/**
	 * Imports the provenance data a sidecar file holds for a content file.
	 *
	 * The same as ImportEmbedded, except the manifest comes from InSidecarFile rather than from inside InContentFile.
	 *
	 * @param InContentFile The content the sidecar describes. Read in full and from the start.
	 * @param InSidecarFile The sidecar, e.g. written by IDataProvenance::SignToSidecar. Read in full and from the start.
	 * @param InFormat MIME type or file extension of InContentFile. Must not be empty.
	 * @return Object used to interact with the provenance data, or null if the sidecar could not be read or does not
	 * bind to InContentFile.
	 */
	virtual TUniquePtr<IDataProvenance> ImportSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat) = 0;

	/**
	 * Loads data that was saved out through IDataProvenance::Save in the past. 
	 * You can then inspect it or append user operations. 
	 * 
	 * @note If you are working with uassets: stop. 
	 * This is an advanced operation that higher level systems like IUnrealAssetProvenanceManager use to implement their logic.
	 * 
	 * @return Object used to interact with provenance data; if you append changes, you must save them out manually using this object.
	 */
	virtual TUniquePtr<IDataProvenance> LoadProvenanceData(FArchive& InProvenanceArchive) = 0;
	
	virtual ~IProvenanceStandard() = default;
};
}
