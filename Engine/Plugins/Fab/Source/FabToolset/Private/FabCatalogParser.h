// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "FabCatalogTypes.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/** Where FabCatalogParser::ParseDownloadInfo lets a download url or a CDN root point. */
enum class EFabDownloadSources : uint8
{
	/** https only. Prod serves nothing else. */
	HttpsOnly,

	/**
	 * https, or a UNC path on the internal \\epicgames.net\ share, which Gamedev serves its builds
	 * from. Chosen from the environment the request went to, never from anything in the response.
	 */
	HttpsAndInternalShare,
};

/**
 * Turns the /p/agents responses into the catalog types.
 *
 * Separate from the HTTP client so that the shape decisions here are testable against captured
 * bodies with no network and no signed-in editor. These routes sit behind a feature gate, so a
 * developer without the flag cannot exercise the client at all and the parser is the only part
 * they can check.
 */
namespace FabCatalogParser
{
	/**
	 * Whether a download location is a UNC path on the internal build share that Gamedev serves.
	 *
	 * Matched through the separator after the host, so that \\epicgames.net.example.com\ - a host
	 * anyone can register - is not taken for it. The Fab module's FabAssetInstaller::IsInternalShareUrl
	 * matches the same paths, and turns only these into file:// urls.
	 */
	bool IsInternalShareUrl(const FString& Url);

	/**
	 * Reads the cursor out of the envelope every /p/agents route shares.
	 *
	 * Two paginators serve these routes depending on a flag on the calling user, so the cursor is
	 * opaque and is echoed back untouched. Preference goes to cursors.next, which is the token
	 * itself; the top-level next is an absolute url and is only read when the former is absent, by
	 * lifting its cursor parameter rather than by requesting the url directly - the url carries the
	 * host the server thinks it is on, which behind a proxy is not the host the editor called.
	 */
	FString ParseNextCursor(const TSharedRef<FJsonObject>& Envelope);

	/**
	 * Parses one assetFormats entry.
	 *
	 * technicalSpecs may be absent or null - older deployments of listing detail leave it out - and then
	 * the format carries its code and name only. Nothing is filled in for what Fab did not report.
	 */
	FFabCatalogAssetFormat ParseAssetFormat(const TSharedRef<FJsonObject>& FormatJson);

	/** Parses one search result. */
	FFabCatalogListing ParseListing(const TSharedRef<FJsonObject>& ListingJson);

	/**
	 * Parses a catalog search response.
	 *
	 * Reports failure separately from an empty page, so a body that cannot be read at all is never
	 * mistaken for a search that matched nothing.
	 */
	bool ParseSearchPage(const FString& ResponseJson, FFabCatalogPage& OutPage, FString& OutError);

	/** Parses a listing detail response, which is a bare object rather than an envelope. */
	bool ParseListingDetail(const FString& ResponseJson, FFabListingDetail& OutDetail, FString& OutError);

	/**
	 * Parses a library search response.
	 *
	 * Each entry's FabUrl is the entry's own fabUrl, which the nested listing does not carry. It is null,
	 * and FabUrl empty, for an entry Fab gives no store page.
	 */
	bool ParseOwnedListingPage(const FString& ResponseJson, FFabOwnedListingPage& OutPage, FString& OutError);

	/** Parses a seller search response. A seller with no id is dropped: nothing can filter on it. */
	bool ParseSellerPage(const FString& ResponseJson, FFabSellerPage& OutPage, FString& OutError);

	/**
	 * Parses a download-info response.
	 *
	 * All or nothing: every entry must carry a url that Sources allows, and a manifest at least one
	 * CDN root that Sources allows. The urls are handed to the download layer, which resolves more
	 * schemes than Fab serves, so a response is never allowed to choose where the editor reads bytes
	 * from - and installing the acceptable part of a multi-file format would leave the user with an
	 * incomplete download and no sign of which part is missing.
	 *
	 * The internal share is opt-in. A UNC path makes Windows connect over SMB and offer the user's
	 * NTLM credentials to whichever host answers, which no Prod response may cause.
	 */
	bool ParseDownloadInfo(
		const FString& ResponseJson,
		FFabDownloadInfo& OutInfo,
		FString& OutError,
		const EFabDownloadSources Sources = EFabDownloadSources::HttpsOnly);

	/**
	 * The message inside an error body, when it carries one.
	 *
	 * These routes answer a missing feature flag with a 404 that is indistinguishable by status
	 * from a listing that does not exist, so the body is the only thing that separates them and it
	 * has to reach the caller rather than be swallowed for a generic message.
	 */
	FString ParseErrorDetail(const FString& ResponseJson);

	/**
	 * The detail of a download-info refusal naming the license agreement the signed-in account has not
	 * accepted, or empty when the body is not one.
	 *
	 * Fab checks the account's own acceptance, and the detail names which agreement applies and links
	 * it. Recognised by the agreement's name, in either form Fab has used: the legal names - the Fab
	 * End User License Agreement and the Epic Content License Agreement - or the older "EULA" spelling.
	 * A refusal naming neither - a license the account lacks, mature content, a region - is not one.
	 */
	FString ParseEulaRefusal(const FString& ResponseJson);

	/**
	 * The detail of a refusal of a listing Fab does not offer in the caller's region, or empty when the body
	 * is not one.
	 *
	 * Fab refuses a free listing whose seller has not declared their EU trader status wherever its DSA rules
	 * apply to the caller. Download info tells a signed-in caller "This content is unavailable in your region";
	 * details and download info tell a signed-out one the content "is subject to region restrictions", with
	 * the listing's Fab link. Recognised by "in your region" or "region restrictions", never by "region" alone.
	 */
	FString ParseRegionRefusal(const FString& ResponseJson);

	/**
	 * Whether an error body is Fab switching the route off: {"detail": ..., "code": "endpoint_disabled"}.
	 *
	 * Each /p/agents route is switched off on its own, answered with a 403. No other 403 from these routes
	 * carries a code, so the code alone separates it from the mature content, EULA, region and sign-in refusals.
	 */
	bool IsEndpointDisabled(const FString& ResponseJson);

	/**
	 * Whether an error body is Fab refusing a mature (18+) listing: {"detail": "Mature content hidden for user"}.
	 *
	 * Listing detail sends it to a signed-out caller, and to an account whose age rating restriction hides
	 * mature content.
	 */
	bool IsMatureContentRefusal(const FString& ResponseJson);
}
