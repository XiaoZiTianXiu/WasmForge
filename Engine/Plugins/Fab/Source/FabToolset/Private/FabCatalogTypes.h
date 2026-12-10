// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Algo/AllOf.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Misc/Char.h"
#include "Misc/CString.h"
#include "Misc/EngineVersion.h"
#include "Misc/Optional.h"

/**
 * Types for the /p/agents API - catalog search, listing detail, library search, download-info and seller search.
 *
 * Everything is keyed on listing uids. A listing becomes an install through download-info, which
 * resolves one format of it - for the Unreal Engine format, one engine version and platform - to a
 * download, and reports the catalog item id and namespace alongside it.
 *
 * FabToolset's own: FFabCatalogClient requests and parses these from Fab's agents API itself, so a
 * new field needs no change to the Fab module's public headers.
 */

/**
 * An engine version as Fab spells it - "UE_5.6" - parsed so that two can be compared.
 *
 * Fab reports versions as unordered strings, and the string is also what download-info takes back,
 * so callers keep the original spelling and compare through this.
 */
struct FFabEngineVersion
{
	int32 Major = -1;
	int32 Minor = -1;

	bool IsValid() const { return Major >= 0 && Minor >= 0; }

	bool IsNewerThan(const FFabEngineVersion& Other) const
	{
		return Major > Other.Major || (Major == Other.Major && Minor > Other.Minor);
	}

	/**
	 * Parses "UE_major.minor". Invalid for anything else.
	 *
	 * Early-access spellings such as "UE_5.0EA" parse as invalid. They predate every engine this
	 * code runs in, so nothing selects them anyway.
	 */
	static FFabEngineVersion Parse(const FString& FabSpelling)
	{
		FFabEngineVersion Version;

		// Plain digits with no leading zero, and few enough that Atoi cannot overflow. Fab writes each
		// version one way, and a caller that checks a version was copied unchanged relies on every
		// other spelling being invalid: IsNumeric would also accept a sign and a decimal point, which
		// let "UE_5.6.1" through as 5.6, and "UE_05.6" names the same version as "UE_5.6".
		auto IsVersionPart = [](const FString& Text)
		{
			return !Text.IsEmpty()
				&& Text.Len() <= 4
				&& (Text.Len() == 1 || Text[0] != TEXT('0'))
				&& Algo::AllOf(Text, [](TCHAR Char) { return FChar::IsDigit(Char); });
		};

		FString MajorText;
		FString MinorText;
		if (!FabSpelling.StartsWith(TEXT("UE_"), ESearchCase::CaseSensitive)
			|| !FabSpelling.RightChop(3).Split(TEXT("."), &MajorText, &MinorText)
			|| !IsVersionPart(MajorText)
			|| !IsVersionPart(MinorText))
		{
			return Version;
		}

		Version.Major = FCString::Atoi(*MajorText);
		Version.Minor = FCString::Atoi(*MinorText);
		return Version;
	}

	static FFabEngineVersion Running()
	{
		const FEngineVersion& Current = FEngineVersion::Current();

		FFabEngineVersion Version;
		Version.Major = Current.GetMajor();
		Version.Minor = Current.GetMinor();
		return Version;
	}
};

/** A listing's thumbnail, as a caller would show it. */
struct FFabCatalogThumbnail
{
	FString Url;
	int32 Width = 0;
	int32 Height = 0;
};

/**
 * What one asset format of a listing offers.
 *
 * The engine versions matter well beyond display: download-info takes one for the Unreal format.
 * Search and library search report them, under each format's technicalSpecs. Listing detail reports
 * them only where Fab's detail route carries technicalSpecs too, which older deployments do not - so a
 * caller that intends to install carries them forward from a search, and treats their absence on a
 * detail as unknown rather than as none.
 */
struct FFabCatalogAssetFormat
{
	/** Format code: "unreal-engine", "unity", "fbx", "glb", "metahuman". */
	FString Code;

	/** Human-readable name of the format. */
	FString Name;

	/**
	 * Engine versions this format supports, as reported: "UE_5.6".
	 *
	 * The Unreal Engine and MetaHuman formats only. Both build per engine version, and Fab reports
	 * them under a key of their own for each; this holds whichever belongs to the format. Empty when
	 * the response carries no technicalSpecs, which says nothing about what the format supports.
	 */
	TArray<FString> EngineVersions;

	/**
	 * The target platforms Fab lists for the Unreal Engine format, as reported: "Windows", "Mac".
	 *
	 * The Unreal Engine format only, for the same reason as EngineVersions: the key is that format's
	 * own, and read for another it would tie an exchange file to platforms. Empty when Fab reports none.
	 */
	TArray<FString> TargetPlatforms;

	/** asset_pack, complete_project, code_plugin or engine, as reported. Empty for non-Unreal formats. */
	FString DistributionMethod;

	bool IsUnrealEngine() const { return Code == TEXT("unreal-engine"); }

	/**
	 * The engine version to install this format for, as Fab spells it, or empty when none fits.
	 *
	 * The newest listed version that is not newer than RunningEngine. Content saved by a newer engine
	 * does not load in an older one, so a newer version is never chosen; a pack whose newest version
	 * is several below the editor is the ordinary case rather than a mismatch.
	 *
	 * RunningEngine is a parameter rather than read here, so that the rule can be exercised against a
	 * fixed engine rather than whichever editor runs the test.
	 */
	FString SelectInstallEngineVersion(const FFabEngineVersion& RunningEngine) const
	{
		FString Selected;
		FFabEngineVersion SelectedVersion;

		for (const FString& Candidate : EngineVersions)
		{
			const FFabEngineVersion CandidateVersion = FFabEngineVersion::Parse(Candidate);
			if (!CandidateVersion.IsValid() || CandidateVersion.IsNewerThan(RunningEngine))
			{
				continue;
			}

			if (Selected.IsEmpty() || CandidateVersion.IsNewerThan(SelectedVersion))
			{
				Selected = Candidate;
				SelectedVersion = CandidateVersion;
			}
		}

		return Selected;
	}

	/** The Unreal Engine format among Formats, or null when there is none. */
	static const FFabCatalogAssetFormat* FindUnrealEngine(const TArray<FFabCatalogAssetFormat>& Formats)
	{
		return Formats.FindByPredicate([](const FFabCatalogAssetFormat& Format) { return Format.IsUnrealEngine(); });
	}
};

/** One license a listing is sold under, as search returns it: an id and a name, and nothing else. */
struct FFabCatalogLicense
{
	/** The license's own id, shared by every listing sold under it. */
	FString Uid;

	/** Display name: "Personal", "Professional", "CC-BY". */
	FString Name;
};

/** What one license costs the signed-in user, in the account's currency, as the Fab website shows it. */
struct FFabLicensePrice
{
	FString CurrencyCode;

	/** Before any discount. */
	double Price = 0.0;

	/** What the user pays now. Equal to Price when nothing is discounted. */
	double DiscountedPrice = 0.0;

	/** The sale's own discount, off Price. Unset when there is no sale. */
	TOptional<int32> DiscountPercentage;

	/** The discount measured from LowestPriorPrice instead. Unset when it would not be a discount. */
	TOptional<int32> EffectiveDiscountPercentage;

	/** The lowest price in the 30 days before the sale started. Unset when there is no sale. */
	TOptional<double> LowestPriorPrice;

	FString DiscountEndDate;
};

/** One license a listing is sold under, as listing detail returns it. */
struct FFabListingLicense : FFabCatalogLicense
{
	/** True for a Creative Commons license or one that costs nothing. */
	bool bIsFree = false;

	/** Unset for an anonymous caller, a license with no offer, or when Fab's price engine fails. */
	TOptional<FFabLicensePrice> Price;
};

/** A listing in the Fab catalog, as search returns it. */
struct FFabCatalogListing
{
	/** The listing's own id. Keys listing detail and download-info. */
	FString Uid;

	FString Title;

	/** The kind of listing, as reported. */
	FString ListingType;

	FString SellerName;

	/** The seller's id. The search's seller filters take this, not SellerName. */
	FString SellerId;

	FString CategoryName;

	/** The listing's page on Fab. */
	FString FabUrl;

	/**
	 * True when at least one license costs nothing or is Creative Commons.
	 *
	 * The others may still cost money. Search reports no price; listing detail says which license is
	 * free and what the others cost.
	 */
	bool bIsFree = false;
	bool bIsMature = false;
	bool bIsDiscounted = false;

	/**
	 * Whether this is a Quixel Megascans listing, whose materials are built only by the Megascans
	 * import - see FFabAssetMetadata::IsQuixel. Fab reports no flag for it, so the parser derives it
	 * from the seller's sellerId or uid. Only Fab's word when bHasSellerIdentity is set; otherwise false
	 * for want of knowing.
	 */
	bool bIsQuixel = false;

	/**
	 * Whether the answer named the seller's sellerId or uid, so that bIsQuixel says what Fab reported
	 * rather than nothing. False when the seller, or both of its ids, was missing or null.
	 */
	bool bHasSellerIdentity = false;

	double AverageRating = 0.0;
	int32 RatingCount = 0;

	TArray<FFabCatalogLicense> Licenses;
	TArray<FFabCatalogThumbnail> Thumbnails;
	TArray<FFabCatalogAssetFormat> AssetFormats;
};

/**
 * One page of results, and the cursor that follows it.
 *
 * NextCursor is opaque and must be echoed back untouched. The server mints it from one of two
 * paginators depending on a feature flag on the calling user, and the two mint incompatible tokens,
 * so a cursor that is parsed or reconstructed is a cursor that works until the flag flips.
 */
struct FFabCatalogPage
{
	TArray<FFabCatalogListing> Listings;
	FString NextCursor;

	bool HasMore() const { return !NextCursor.IsEmpty(); }
};

/**
 * Filters for a catalog search.
 *
 * Only the subset a caller in the editor has any use for: the library search's filters, plus free
 * and a minimum rating. The endpoint accepts a great many more - tags, engine versions, polygon
 * counts - which nothing here asks for.
 */
struct FFabCatalogSearchFilter
{
	/** Free text. The endpoint caps this at 500 characters. */
	FString Query;

	/**
	 * Format codes to restrict to. Defaults to the Unreal format when left empty.
	 *
	 * Defaulted rather than left open because an editor-side caller wants Unreal content, and an
	 * unrestricted search ranks every format together. The endpoint ignores a code it does not
	 * know rather than rejecting it, so an invalid one here widens the search instead of failing it.
	 */
	TArray<FString> AssetFormats;

	/** Sort order, as the endpoint names them. Empty uses the endpoint's own default. */
	FString SortBy;

	bool bFreeOnly = false;

	/**
	 * As FFabOwnedListingFilter takes them, each empty for no restriction. The endpoint rejects a
	 * listing type, category, tag or license it does not know, naming the field. An unknown seller
	 * matches nothing.
	 */
	TArray<FString> ListingTypes;
	TArray<FString> Categories;

	/** Seller ids, as FFabCatalogListing::SellerId reports them. */
	TArray<FString> Sellers;
	TArray<FString> ExcludedSellers;

	TArray<FString> Licenses;

	/** Tag slugs, each of which a result must carry, as FFabOwnedListingFilter::Tags. */
	TArray<FString> Tags;

	/** Results to return. The endpoint caps this at 24. 0 means the client's default. */
	int32 MaxResults = 0;

	/** Opaque cursor from a previous page. */
	FString Cursor;

	/**
	 * Only listings whose average rating is at least this many stars, as min_average_rating takes it:
	 * a whole number from 1 to 5. 0, the default, applies no rating filter. Sent as given; the endpoint
	 * rejects a value it does not take.
	 */
	int32 MinAverageRating = 0;
};

/**
 * Why a catalog request failed, where a caller acts on the difference.
 *
 * The message passed beside it is still what to show. This is for a caller that has to decide what to
 * do next, so that it decides on a value the client set rather than on the wording of a message.
 */
enum class EFabCatalogFailure : uint8
{
	/** The request succeeded. */
	None,

	/**
	 * Any failure without a kind of its own below: no connection, a timeout, a server error,
	 * throttling, a token Fab refused, or a response that could not be read.
	 */
	Other,

	/**
	 * Fab switched the route off on purpose ({"code": "endpoint_disabled"}). A retry gets the same
	 * answer, and it says nothing about the listing.
	 */
	EndpointDisabled,

	/**
	 * 404: no such listing, or one that is not publicly visible - which a listing its owner can still
	 * download may be.
	 */
	NotFound,

	/** 403 refusing mature (18+) content to this caller: signed out, or an age rating restriction. */
	MatureContentHidden,
};

/** Full detail for one listing. */
struct FFabListingDetail
{
	FString Uid;
	FString Title;
	FString Description;
	FString ListingType;

	FString SellerName;
	FString CategoryName;

	TArray<FString> Tags;

	/** Each priced on its own. The listing has no single price. */
	TArray<FFabListingLicense> Licenses;

	/** See FFabCatalogListing::bIsFree. */
	bool bIsFree = false;
	bool bIsMature = false;

	/** Whether the seller forbids AI training on this listing, and whether it was AI-generated. */
	bool bIsAiForbidden = false;
	bool bIsAiGenerated = false;

	/** See FFabCatalogListing::bIsQuixel. */
	bool bIsQuixel = false;

	/** See FFabCatalogListing::bHasSellerIdentity. */
	bool bHasSellerIdentity = false;

	/**
	 * Whether a priced license is discounted to nothing for now, as Fab's limited-time free program
	 * does, and when the offer ends, as Fab reports it. Only detail can say: search reports that a
	 * discount exists, not how much it takes off. The license's Price stays the undiscounted one.
	 */
	bool bIsLimitedTimeFree = false;
	FString LimitedTimeFreeUntil;

	double AverageRating = 0.0;
	int32 RatingCount = 0;

	FString PublishedAt;

	/**
	 * The listing's page on Fab, for a caller that wants to send the user there.
	 *
	 * Read from fabUrl. The route's externalUrl names where off-Fab content is hosted, and is null otherwise.
	 */
	FString FabUrl;

	TArray<FFabCatalogThumbnail> Thumbnails;

	/**
	 * Format codes only, as AssetFormats lists them. Kept for callers written before AssetFormats.
	 */
	TArray<FString> AssetFormatCodes;

	/**
	 * Each format, with what Fab reports it supports: engine versions, target platforms and the Unreal
	 * format's distribution method, from its technicalSpecs.
	 *
	 * Older deployments of the detail route report which formats exist but not what they support, and
	 * leave those empty. Empty there means unreported, not unsupported: a caller that needs them keeps
	 * them from the search hit when this route has none.
	 */
	TArray<FFabCatalogAssetFormat> AssetFormats;

	/**
	 * Why the lookup failed, passed in place of a detail beside the failure's message. None on success.
	 *
	 * A detail that failed has nothing else set, so this is the only field worth reading on one.
	 */
	EFabCatalogFailure Failure = EFabCatalogFailure::None;
};

/**
 * One entry in the signed-in user's Fab library.
 *
 * Carries everything an install needs: ListingUid keys download-info, and the Unreal format's engine
 * versions and distribution method say which build to ask for and which install to start.
 */
struct FFabOwnedListing
{
	/** The listing this entitlement is for. Keys listing detail and download-info. */
	FString ListingUid;

	FString Title;
	FString ListingType;
	FString SellerName;

	/** The listing's page on Fab. Empty for an entry Fab gives none, as for one not acquired as a listing. */
	FString FabUrl;

	/** The seller's id. The library search's seller filters take this, not SellerName. */
	FString SellerId;

	/** Slugs of the licenses the entitlement grants, as the library search's license filter takes them. */
	TArray<FString> LicenseSlugs;

	/** See FFabCatalogListing::bIsQuixel. */
	bool bIsQuixel = false;

	/** See FFabCatalogListing::bHasSellerIdentity. */
	bool bHasSellerIdentity = false;

	/** How it was acquired, as reported. */
	FString Source;

	FString CreatedAt;

	/**
	 * Whether Fab will issue a download url for this entitlement.
	 *
	 * False for things that are owned but not downloadable. Reported rather than filtered on, so a
	 * caller can say which of the user's own assets it cannot fetch.
	 */
	bool bCanRequestDownloadUrl = false;

	/**
	 * Whether the listing is still live on Fab.
	 *
	 * An entitlement outlives its listing, and a listing that is no longer live reports no formats
	 * and no thumbnails - so this is what explains an owned entry that offers nothing. True when the
	 * response does not say, so that a missing field never reads as a withdrawn listing.
	 */
	bool bIsActiveInLive = true;

	TArray<FFabCatalogThumbnail> Thumbnails;
	TArray<FFabCatalogAssetFormat> AssetFormats;
};

/** A page of owned listings. */
struct FFabOwnedListingPage
{
	TArray<FFabOwnedListing> Listings;
	FString NextCursor;

	bool HasMore() const { return !NextCursor.IsEmpty(); }
};

/** Filters for a library search, applied by the endpoint. */
struct FFabOwnedListingFilter
{
	FString Query;

	/** Format codes. Empty means every format the user owns, which is the useful default here. */
	TArray<FString> AssetFormats;

	/**
	 * The rest of the website library's filters, each empty for no restriction. The endpoint rejects
	 * a listing type, category or tag it does not know, naming the field. An unknown license or seller
	 * matches nothing.
	 */
	TArray<FString> ListingTypes;
	TArray<FString> Categories;

	/** Seller ids, as FFabOwnedListing::SellerId reports them. */
	TArray<FString> Sellers;
	TArray<FString> ExcludedSellers;

	TArray<FString> Licenses;

	/**
	 * Tag slugs, each of which a result must carry. The website's style and technical-feature filters
	 * are tags as well: the endpoint merges them into this one.
	 */
	TArray<FString> Tags;

	/** Only entitlements added to the library on or after this day, as YYYY-MM-DD. Empty for no limit. */
	FString AddedSince;

	/** As FFabCatalogSearchFilter::MinAverageRating: a whole number from 1 to 5, or 0 for no rating filter. */
	int32 MinAverageRating = 0;

	/** Sort order, as the endpoint names them. Empty uses the endpoint's own default. */
	FString SortBy;

	/** Results to return. The endpoint caps this at 24. 0 means the client's default. */
	int32 MaxResults = 0;

	FString Cursor;
};

/** A Fab seller, as seller search returns it. Public profile fields only. */
struct FFabSeller
{
	/** What the catalog and library searches' seller filters take. */
	FString SellerId;

	FString SellerName;

	/** As the seller's Fab profile shows it: trader, non-trader or undeclared, as reported. */
	FString TraderStatus;

	/** The seller's page on Fab. */
	FString ProfileUrl;
};

/** A page of sellers. See FFabCatalogPage for the cursor. */
struct FFabSellerPage
{
	TArray<FFabSeller> Sellers;
	FString NextCursor;

	bool HasMore() const { return !NextCursor.IsEmpty(); }
};

/** What a seller search asks for. */
struct FFabSellerSearchFilter
{
	/** A seller's name or part of it. The endpoint takes 3 to 250 characters, and rejects anything else. */
	FString Query;

	/** Results to return. The endpoint caps this at 24. 0 means the client's default. */
	int32 MaxResults = 0;

	FString Cursor;
};

/**
 * What Fab resolved one file of a format to, which decides how it reaches the editor.
 *
 * Taken from the response's type rather than from the format, so route on IsManifest(), never on
 * the format code.
 */
enum class EFabDownloadKind : uint8
{
	/**
	 * A BuildPatchServices manifest plus CDN roots, which FabAssetInstaller's pack and plugin
	 * workflows take. The Unreal Engine format resolves to this.
	 */
	Manifest,

	/**
	 * A single signed file. DownloadUrl is the file itself and there are no CDN roots, so this does
	 * not go to BuildPatchServices. fbx, glb, gltf and usd resolve to this; metahuman usually does.
	 */
	File,
};

/** One resolved download, ready to hand to the route its kind selects. */
struct FFabResolvedDownload
{
	EFabDownloadKind Kind = EFabDownloadKind::Manifest;

	/**
	 * Manifest url for a Manifest download, the file itself for a File one.
	 *
	 * Signed and short-lived either way - see ExpiresAt - so it is fetched rather than stored, and
	 * never surfaced to a caller that only needs to know a download was located.
	 */
	FString DownloadUrl;

	/** CDN roots. Manifest only: a File download is served whole from DownloadUrl. */
	TArray<FString> DistributionPointBaseUrls;

	/** Fab's own format code for the file, as reported: "unreal-engine", "asset-format/metahuman". */
	FString AssetFormat;

	/**
	 * The file's name, from the last segment of DownloadUrl's path: "Rock_High.zip", "Groom.mhpkg".
	 *
	 * The response names no file, and a format can resolve to several. This is what tells them apart
	 * to a person choosing one, and its extension is what says which import workflow can take it.
	 */
	FString FileName;

	/**
	 * Identifies one file of a format. Unlike DownloadUrl it carries no signature and does not
	 * expire, so it is what a caller passes back to choose among several files.
	 */
	FString ArtifactId;

	/** When the signed url stops working, ISO-8601. Fab issues these with minutes of life. */
	FString ExpiresAt;

	bool IsManifest() const { return Kind == EFabDownloadKind::Manifest; }
};

/**
 * What download-info resolved one format of a listing to.
 *
 * ItemId and Namespace name the catalog item behind the listing. An install keys on the listing uid
 * rather than on ItemId, as the Fab tab does - see FFabCatalogClient::GetDownloadInfo.
 */
struct FFabDownloadInfo
{
	FString ItemId;
	FString Namespace;

	/**
	 * One manifest for the Unreal Engine format - the build for the requested engine version and
	 * platform - and one file per entry for every other format. Never empty on success.
	 */
	TArray<FFabResolvedDownload> Downloads;
};

/** Which format of which listing to resolve with download-info. */
struct FFabDownloadInfoRequest
{
	/** The listing's uid, from a search or library result. */
	FString ListingUid;

	/** Format code, e.g. "unreal-engine" or "glb". Required. */
	FString AssetFormat;

	/**
	 * Engine version as Fab spells it, "UE_5.6". Required for the Unreal Engine format, which builds
	 * separately per engine version - see FFabCatalogAssetFormat::SelectInstallEngineVersion.
	 */
	FString EngineVersion;
};

DECLARE_DELEGATE_ThreeParams(FFabCatalogSearchDelegate, bool /*bOk*/, const FFabCatalogPage& /*Page*/, const FString& /*Error*/);
DECLARE_DELEGATE_ThreeParams(FFabListingDetailDelegate, bool /*bOk*/, const FFabListingDetail& /*Detail*/, const FString& /*Error*/);
DECLARE_DELEGATE_ThreeParams(FFabOwnedListingDelegate, bool /*bOk*/, const FFabOwnedListingPage& /*Page*/, const FString& /*Error*/);
DECLARE_DELEGATE_ThreeParams(FFabDownloadInfoDelegate, bool /*bOk*/, const FFabDownloadInfo& /*Info*/, const FString& /*Error*/);
DECLARE_DELEGATE_ThreeParams(FFabSellerSearchDelegate, bool /*bOk*/, const FFabSellerPage& /*Page*/, const FString& /*Error*/);
