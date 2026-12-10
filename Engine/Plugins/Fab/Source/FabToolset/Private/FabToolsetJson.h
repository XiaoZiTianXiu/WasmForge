// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

#include "FabCatalogTypes.h"

/**
 * What the Fab tools hand back to the model, and the check on what it may hand in.
 *
 * Split out of UFabToolset because the decisions here depend only on their arguments - which
 * fields a result carries, what an install result is allowed to claim, which identifiers are
 * accepted - so they can be tested without a loaded Fab plugin or a signed-in user.
 */
namespace FabToolsetJson
{
	/**
	 * Whether an identifier is one the tools will pass on.
	 *
	 * Listing ids are opaque strings the model is told to copy from a result, and nothing obliges
	 * it to. A listing id becomes a url path segment, and then the installed asset's id, which the
	 * install workflows turn into a directory name. Both are reasons to bound the character set
	 * rather than trust what arrives.
	 *
	 * Dots pass, because engine versions carry them - "UE_5.7" is one. An id that starts or ends with
	 * a dot does not: that rules out "." and "..", which a path or url reads as the current and the
	 * parent directory rather than as a name. An asset id of "." would make the download cache itself
	 * the install directory. Nothing Fab issues - uuids, hex item ids, names like "MyPackV2_5.6" -
	 * starts or ends with one. ".." is refused inside an id as well.
	 *
	 * The ranges are written out rather than deferred to FChar, whose classifiers accept letters
	 * from any script. A Cyrillic homoglyph is not an identifier Fab issued.
	 *
	 * An empty id is rejected too, so that this answers the whole question rather than half of it.
	 *
	 * That is the whole guarantee: non-empty, ASCII letters, digits, '-', '_' and '.', no leading or
	 * trailing dot, and no "..". It is not a check that a string is a valid Windows file name -
	 * "CON" passes. A listing id reaches a directory name only after download-info has resolved it,
	 * so only a uid Fab issued gets that far, and the Fab tab passes the same ids to the same
	 * workflows unchecked.
	 */
	bool IsSafeIdentifier(const FString& Id);

	/**
	 * Whether a caller's date is a calendar day written YYYY-MM-DD.
	 *
	 * Checked rather than forwarded: the library route parses dates leniently, so "03/04/2026" would come
	 * back filtered by a day the user may not have meant, with nothing to say so.
	 */
	bool IsIsoDate(const FString& Date);

	/**
	 * A caller-supplied title, as it may appear in the editor's download notification.
	 *
	 * The title reaches these tools from the model rather than from Fab: the download response
	 * carries no name, so the only copy of it is the one a search result returned. It is a
	 * display string and not an identifier, so spaces and punctuation pass where IsSafeIdentifier
	 * would reject them - but it is bounded in length and stripped of control characters, because
	 * the editor renders it in a notification sized for a name. The Interchange import also names its
	 * folder under /Game/Fab after it, through FAssetUtils::SanitizeFolderName, which replaces every
	 * path and object-path character - so the title cannot reach outside that folder either.
	 *
	 * @param Fallback returned when nothing usable survives. Pass the listing id.
	 */
	FString SanitizeDisplayTitle(const FString& Title, const FString& Fallback);

	/**
	 * Whether install_fab_listing installs a format: unreal-engine, glb, gltf, fbx, converted-files or
	 * metahuman.
	 *
	 * The set is what FabAssetInstaller has a workflow for. Every other format a listing can carry -
	 * unity, usd, blender and the rest - downloads as files the editor has no import route for.
	 */
	bool IsInstallableFormat(const FString& AssetFormat);

	/** Which install a distribution method starts, and whether it is one these tools can start. */
	enum class EFabInstallKind : uint8
	{
		/**
		 * Not something this editor installs: engine, complete_project - a whole project, which the
		 * pack download refuses - or a method Fab added after this was written.
		 */
		Unsupported,

		/** asset_pack - content imported into the open project. */
		Content,

		/** code_plugin - a plugin written to the project and usable only after a restart. */
		Plugin,
	};

	/**
	 * Reads a distributionMethod from a search result's install option.
	 *
	 * The resolved download is identical for content and for a plugin - a BuildPatchServices
	 * manifest - so the distribution method is the only thing that says which install to start.
	 * Getting it wrong is not a failed install but a wrong one: a plugin unpacked as content leaves
	 * source and binaries under the project's Content directory and mounts nothing.
	 *
	 * Case-insensitive, because Fab's own spelling has changed case between its APIs - the /p/agents
	 * routes say asset_pack where earlier ones said ASSET_PACK - and the word, not its case, is what
	 * selects the install.
	 *
	 * Unsupported covers both a method this editor cannot install and a value the caller made up,
	 * because the two have the same remedy: go back to the search result and read the field.
	 */
	EFabInstallKind GetInstallKind(const FString& DistributionMethod);

	/**
	 * The FFabAssetMetadata::AssetType that routes one downloaded file of a non-Unreal format to its
	 * import workflow, or empty when the editor does not import that file.
	 *
	 * Decided per file rather than per format. A converted-files download is whatever Fab converted
	 * the upload into - glb, usdz, obj - and has no workflow of its own, so each file is routed by its
	 * extension, and a file of a format this editor does not read is left out rather than handed to a
	 * workflow that would import nothing. The Interchange formats accept a zip as well, which their
	 * workflow unpacks before looking for the model inside.
	 */
	FString GetImportAssetType(const FString& AssetFormat, const FString& FileName);

	/**
	 * The formats IsInstallableFormat accepts, which search_fab_listings asks for when the caller names none.
	 * In order of preference, which GetInstallOptions sorts its options by: fbx comes after every format but
	 * converted-files and metahuman.
	 */
	const TArray<FString>& GetInstallableFormats();

	/**
	 * The format codes a search asks Fab for, from a caller's comma-separated AssetFormats, or false,
	 * with OutFormats empty, when one of them is not a format Fab recognises.
	 *
	 * Empty when the caller names none, and each tool decides what that means: search_fab_listings asks
	 * for GetInstallableFormats, because the rest download as files this editor cannot import, and
	 * search_fab_my_library for every format the user owns. glb and gltf each bring converted-files with
	 * them. The search routes match a listing that has any of the codes.
	 */
	bool ResolveAssetFormatFilter(const FString& AssetFormats, TArray<FString>& OutFormats);

	/** One way install_fab_listing can install a listing: the arguments it takes besides listingId and title. */
	struct FInstallOption
	{
		FString AssetFormat;

		/** The engine version to install for. The Unreal Engine and MetaHuman formats only. */
		FString EngineVersion;

		/** The Unreal Engine format only: which of the content and plugin installs to start. */
		FString DistributionMethod;
	};

	/**
	 * The formats of a listing this editor can install, with what install_fab_listing needs for each, in
	 * the order of GetInstallableFormats rather than Fab's.
	 *
	 * Ownership is not considered - see GetInstallability for that. The Unreal format is offered only
	 * with a distribution method this editor installs and a build it can load, and MetaHuman only with
	 * a loadable build when Fab lists any.
	 *
	 * @param bIsQuixel when a Megascans listing is offered gltf, gltf replaces the other Interchange
	 *        formats. Only gltf reaches the Megascans import, which builds the materials;
	 *        fbx and glb import the mesh with untextured materials.
	 * @param OutReason why an installable format that is present is not offered, phrased for the
	 *        user. The Unreal format's reason is kept over another format's - MetaHuman with no
	 *        loadable build - because it is the format most listings are bought for. Empty when no
	 *        such format was skipped.
	 * @param RunningEngine the engine to select builds for. A parameter rather than read here so that
	 *        the rule can be exercised against a fixed engine.
	 */
	TArray<FInstallOption> GetInstallOptions(
		const TArray<FFabCatalogAssetFormat>& Formats,
		bool bIsQuixel,
		const FFabEngineVersion& RunningEngine,
		FString& OutReason);

	/**
	 * Whether install_fab_listing can install an owned listing into this editor, and in which formats.
	 *
	 * Decided here rather than left to the model, so that search_fab_my_library can say up front
	 * which results install and why the others do not, instead of the model finding out by calling
	 * install_fab_listing and failing.
	 */
	struct FInstallability
	{
		TArray<FInstallOption> Options;

		/** Why there is no option, phrased for the user. Empty when there is at least one. */
		FString Reason;

		bool IsInstallable() const { return !Options.IsEmpty(); }
	};

	FInstallability GetInstallability(const FFabOwnedListing& Owned, const FFabEngineVersion& RunningEngine);

	/**
	 * How install_fab_listing routes a gltf archive once listing detail has answered, or failed to: true
	 * with bOutIsQuixel set, or false with OutError, phrased for the caller, when it must not be installed.
	 *
	 * Only a gltf zip reaches the Megascans import, and only Fab's own answers say whether a listing is
	 * Megascans. A wrong guess either way imports it wrongly, so nothing is ever decided by guessing:
	 * - Detail answered and named the seller: its seller decides.
	 * - Detail answered without naming the seller, or refused the listing itself - not found, as a listing
	 *   no longer public is, or mature content hidden from this account: KnownQuixel decides, when an
	 *   earlier answer from Fab in this session and environment named the seller - see
	 *   FFabCatalogClient::FindKnownQuixelListing. Neither a 404 nor a detail without a seller proves anything, so
	 *   without one the install fails and says why, rather than taking the generic import.
	 * - Fab switched the route off: fails, and says so on its own, so that it is not mistaken for a
	 *   retryable failure or for a missing listing.
	 * - Any other failure says nothing about the listing: fails, with its cause.
	 *
	 * Decided on Detail.Failure, which the client sets, rather than on DetailError's wording.
	 */
	bool ResolveGltfArchiveRoute(
		bool bDetailOk,
		const FFabListingDetail& Detail,
		const FString& DetailError,
		const TOptional<bool>& KnownQuixel,
		bool& bOutIsQuixel,
		FString& OutError);

	/**
	 * An install_fab_listing result. Reports a started download, never a finished install.
	 *
	 * Title is echoed back rather than taken on trust: it arrives from the caller, and
	 * SanitizeDisplayTitle may have shortened it or replaced it with the listing id. The editor's
	 * notification shows whatever this field holds, so a caller that reports something else is
	 * naming a download the user cannot see.
	 *
	 * @param EngineVersion omitted from the result when empty, as it is for most formats.
	 *
	 * Kind must not be Unsupported - there is no started install to describe.
	 */
	FString SerializeInstallStarted(
		const FString& ListingId,
		const FString& AssetFormat,
		const FString& EngineVersion,
		const FString& Title,
		EFabInstallKind Kind);

	/**
	 * An install_fab_listing result for an asset already being installed.
	 *
	 * Separate from the started case because FabAssetInstaller::InstallAsset drops a duplicate with
	 * only a log line. Reporting "the download has started" for a call that did nothing tells the
	 * user something untrue about their own click.
	 *
	 * A value rather than an error: the asset really is being installed, just not by this call.
	 *
	 * Title is the caller's own, echoed so that it has a name to report. Unlike the started case it
	 * is not what the on-screen notification says: the install that is running was started
	 * elsewhere, possibly from the Fab tab, and named itself.
	 */
	FString SerializeInstallAlreadyRunning(const FString& ListingId, const FString& AssetFormat, const FString& Title);

	/**
	 * Whether every file carries a fileId that a "choose-file" result can be answered with: present,
	 * accepted by IsSafeIdentifier, and different from every other file's.
	 *
	 * Fab does not promise an artifactId on each file. Without this check the caller would be offered
	 * a choice it cannot make: install_fab_listing rejects an unsafe fileId, and an empty or repeated
	 * one cannot pick out a single file, so every answer leads back to the same choice.
	 *
	 * Compared without case, as install_fab_listing matches a fileId.
	 */
	bool HasDistinctFileIds(const TArray<FFabResolvedDownload>& Files);

	/**
	 * An install_fab_listing result for a format that resolved to several files the editor can import.
	 *
	 * Nothing is started. The files differ in ways download-info does not describe - quality tiers,
	 * variants, parts - and their names are the only hint, so the choice goes back to the caller and
	 * the user rather than being made here. Each file carries the fileId to pass back.
	 *
	 * Takes the resolved downloads but emits no url: those are signed and expire in minutes, and a
	 * tool result would keep them in the conversation long after.
	 *
	 * Only for files that pass HasDistinctFileIds.
	 */
	FString SerializeChooseFile(
		const FString& ListingId,
		const FString& AssetFormat,
		const FString& Title,
		const TArray<FFabResolvedDownload>& Files);

	/** A fab_sign_in result. Reports an opened browser, never a signed-in user. */
	FString SerializeSignInStarted();

	/**
	 * A search_fab_listings result: { query, results: [...], nextCursor }.
	 *
	 * Ownership is left unsaid: the route reports none, and a field guessed here would be read as
	 * fact. Each result does carry installOptions, as a library result does, so that a caller can
	 * tell usable listings apart before anything is bought, and can install a free one from here.
	 */
	FString SerializeCatalogPage(const FString& Query, const FFabCatalogPage& Page, const FFabEngineVersion& RunningEngine);

	/**
	 * A get_fab_listing_details result.
	 *
	 * The description is bounded rather than emitted whole. Fab descriptions run to thousands of
	 * words of marketing copy, and all of it would stay in the agent's context for the rest of the
	 * conversation to answer a question a paragraph settles.
	 *
	 * assetFormats lists the format codes, as it always has. engineVersions, targetPlatforms and
	 * distributionMethod describe the Unreal format, as in a search result, and only when the detail
	 * route reported them: each is omitted rather than emitted empty, so that an older deployment that
	 * reports none cannot be read as "supports no engine version" or "no platform".
	 */
	FString SerializeListingDetail(const FFabListingDetail& Detail);

	/**
	 * A search_fab_my_library result: { query, results: [...], nextCursor }.
	 *
	 * Every result is marked owned, which is the one thing this route knows that the listing search
	 * does not, and carries its GetInstallability verdict: installOptions when it installs,
	 * notInstallableReason when it does not. fabUrl is the listing's page whenever the parser has one -
	 * see FFabOwnedListing::FabUrl - and omitted otherwise.
	 */
	FString SerializeOwnedListingPage(const FString& Query, const FFabOwnedListingPage& Page, const FFabEngineVersion& RunningEngine);

	/** A search_fab_sellers result: { query, results: [{ sellerId, sellerName, traderStatus, profileUrl }], nextCursor }. */
	FString SerializeSellerPage(const FString& Query, const FFabSellerPage& Page);
}
