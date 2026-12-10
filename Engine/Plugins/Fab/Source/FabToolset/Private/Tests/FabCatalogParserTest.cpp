// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FabCatalogParser.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const auto CatalogParserTestFlags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;

	/**
	 * Shaped after a /p/agents/listings/search response.
	 *
	 * Deliberately keeps the awkward cases rather than tidy ones: a listing whose thumbnails nest
	 * inside an images array and one that carries the url flat, a free listing with no ratings, a
	 * non-Unreal format with no technicalSpecs, a taxonomy array of objects next to one of bare
	 * strings, and an entry with no uid at all.
	 */
	const FString SearchPageJson = TEXT(R"JSON(
{
  "results": [
    {
      "uid": "9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b",
      "title": "Medieval Village Pack",
      "fabUrl": "https://www.fab.com/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b",
      "listingType": "3d-model",
      "isFree": false,
      "isMature": false,
      "isDiscounted": true,
      "category": { "uid": "c1", "name": "Environments", "path": "environments", "slug": "environments" },
      "user": { "uid": "u1", "sellerId": "s1", "sellerName": "Stonebridge Studios", "isSeller": true },
      "tags": [ { "uid": "t1", "name": "medieval", "slug": "medieval" }, { "uid": "t2", "name": "village", "slug": "village" } ],
      "ratings": { "averageRating": 4.6, "total": 128 },
      "licenses": [ { "name": "Personal", "uid": "l1" }, { "name": "Professional", "uid": "l2" } ],
      "thumbnails": [
        { "uid": "m1", "type": "image", "images": [
            { "uid": "i1", "url": "https://media.example/village-thumb.jpg", "width": 256, "height": 256, "size": 1 },
            { "uid": "i2", "url": "https://media.example/village-large.jpg", "width": 1024, "height": 1024, "size": 2 }
        ] }
      ],
      "assetFormats": [
        {
          "fileSizesRange": null,
          "assetFormatType": { "code": "unreal-engine", "name": "Unreal Engine", "icon": "unreal-engine", "groupName": "Game Engine Formats" },
          "technicalSpecs": {
            "technicalDetails": "<p>Number of Unique Meshes: 88</p>",
            "unrealEngineEngineVersions": [ "UE_5.4", "UE_5.6", "UE_5.5" ],
            "unrealEngineTargetPlatforms": [ "Windows", "Mac" ],
            "unrealEngineDistributionMethod": "asset_pack"
          }
        },
        {
          "fileSizesRange": { "lower": 781526, "upper": 781526 },
          "assetFormatType": { "code": "fbx", "name": "FBX", "icon": "fbx", "groupName": "3D Exchange Formats" }
        }
      ]
    },
    {
      "uid": "11aa22bb-33cc-44dd-8eff-001122334455",
      "title": "Free Rock Kit",
      "listingType": "3d-model",
      "isFree": true,
      "category": { "name": "Props" },
      "user": { "sellerName": "Quarry Assets" },
      "tags": [ "rocks", "nature" ],
      "ratings": { "averageRating": 0, "total": 0 },
      "thumbnails": [
        { "url": "https://media.example/rock.jpg", "width": 512, "height": 512 }
      ],
      "assetFormats": [
        {
          "assetFormatType": { "code": "unreal-engine", "name": "Unreal Engine" },
          "technicalSpecs": {
            "unrealEngineEngineVersions": [ "UE_5.3" ],
            "unrealEngineDistributionMethod": "complete_project"
          }
        }
      ]
    },
    {
      "title": "Listing With No Uid",
      "listingType": "3d-model"
    }
  ],
  "cursors": { "next": "bz0x", "previous": null },
  "next": "https://internal.fab.svc/p/agents/listings/search?count=24&cursor=bz0x",
  "previous": null,
  "aggregations": null
}
)JSON");

	/**
	 * Shaped after a /p/agents/listings/{uid} response to a signed-in caller.
	 *
	 * The first license is priced and on sale. The second has priceInfo null, as a license with no
	 * offer does. The assetFormats here carry assetFormatType and containsPack and nothing else, as on
	 * deployments whose detail route reports no technicalSpecs - the reason a caller cannot count on
	 * reading engine versions back from a detail call. ListingDetailWithSpecsJson is the newer shape.
	 */
	const FString ListingDetailJson = TEXT(R"JSON(
{
  "uid": "9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b",
  "title": "Medieval Village Pack",
  "description": "A complete medieval village with modular buildings.",
  "listingType": "3d-model",
  "category": { "name": "Environments" },
  "user": { "uid": "u1", "sellerName": "Stonebridge Studios", "profileUrl": "https://fab.com/sellers/stonebridge" },
  "tags": [ { "name": "medieval" }, { "name": "modular" } ],
  "licenses": [
    {
      "uid": "l1", "listingLicenseId": "ll1", "name": "Personal", "slug": "personal", "group": "standard",
      "isFree": false, "offerId": "o1",
      "priceInfo": {
        "offerId": "o1", "currencyCode": "EUR", "price": 11.35, "discountedPrice": 9.08,
        "discountPercentage": 20, "effectiveDiscountPercentage": 13, "lowestPriorPrice": 10.5,
        "discountStartDate": "2026-10-20T00:00:00Z", "discountEndDate": "2026-11-03T00:00:00Z",
        "vat": 1.51, "vatRate": 0.2
      }
    },
    {
      "uid": "l2", "listingLicenseId": "ll2", "name": "Professional", "slug": "professional", "group": "standard",
      "isFree": false, "offerId": "o2", "priceInfo": null
    }
  ],
  "isFree": false,
  "isMature": false,
  "isAiForbidden": true,
  "isAiGenerated": false,
  "ratings": { "averageRating": 4.6, "total": 128, "rating5": 90, "rating4": 30 },
  "publishedAt": "2025-11-02T09:14:00Z",
  "firstPublishedAt": "2025-11-02T09:14:00Z",
  "externalUrl": null,
  "fabUrl": "https://www.fab.com/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b",
  "commentThreadStatus": "open",
  "thumbnails": [ { "images": [ { "url": "https://media.example/village-thumb.jpg" } ] } ],
  "assetFormats": [
    { "assetFormatType": { "code": "unreal-engine", "name": "Unreal Engine" }, "containsPack": true },
    { "assetFormatType": { "code": "fbx", "name": "FBX" }, "containsPack": false }
  ]
}
)JSON");

	/**
	 * Shaped after a /p/agents/listings/{uid} response from a deployment whose detail route carries
	 * technicalSpecs, as search does: the Unreal format with engine versions, target platforms and its
	 * distribution method, a MetaHuman format with its own versions, and an fbx format whose specs are null.
	 */
	const FString ListingDetailWithSpecsJson = TEXT(R"JSON(
{
  "uid": "9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b",
  "title": "Medieval Village Pack",
  "description": "A complete medieval village with modular buildings.",
  "listingType": "3d-model",
  "user": { "uid": "u1", "sellerName": "Stonebridge Studios" },
  "isFree": false,
  "fabUrl": "https://www.fab.com/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b",
  "assetFormats": [
    {
      "assetFormatType": { "code": "unreal-engine", "name": "Unreal Engine" },
      "containsPack": true,
      "technicalSpecs": {
        "technicalDetails": "<p>Number of Unique Meshes: 88</p>",
        "unrealEngineEngineVersions": [ "UE_5.4", "UE_5.5", "UE_5.6" ],
        "unrealEngineTargetPlatforms": [ "Windows", "Mac", "Linux" ],
        "unrealEngineDistributionMethod": "asset_pack"
      }
    },
    {
      "assetFormatType": { "code": "metahuman", "name": "MetaHuman" },
      "technicalSpecs": { "metahumanEngineVersions": [ "UE_5.6" ], "unrealEngineTargetPlatforms": [ "Windows" ] }
    },
    { "assetFormatType": { "code": "fbx", "name": "FBX" }, "containsPack": false, "technicalSpecs": null }
  ]
}
)JSON");

	/**
	 * Shaped after a /p/agents/library/search response.
	 *
	 * The second entry is a Unity asset, the third a listing that is no longer live and has no
	 * formats, and the fourth an entitlement with no listing at all.
	 */
	const FString LibraryPageJson = TEXT(R"JSON(
{
  "results": [
    {
      "uid": "ent-0001",
      "status": "active",
      "source": "purchase",
      "createdAt": "2026-01-14T18:22:10Z",
      "canRequestDownloadUrl": true,
      "isDragAndDroppable": true,
      "entitlement": { "licenses": [ { "name": "Professional", "slug": "professional", "path": "professional" } ] },
      "listing": {
        "uid": "9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b",
        "title": "Medieval Village Pack",
        "listingType": "3d-model",
        "isActiveInLive": true,
        "publisher": { "sellerName": "Stonebridge Studios", "sellerId": "s1" },
        "thumbnails": [ { "images": [ { "url": "https://media.example/village-thumb.jpg" } ] } ],
        "assetFormats": [
          {
            "assetFormatType": { "code": "unreal-engine", "name": "Unreal Engine" },
            "technicalSpecs": { "unrealEngineEngineVersions": [ "UE_5.6" ], "unrealEngineDistributionMethod": "asset_pack" }
          }
        ]
      }
    },
    {
      "uid": "ent-0002",
      "status": "active",
      "source": "free",
      "createdAt": "2026-02-01T11:00:00Z",
      "fabUrl": null,
      "canRequestDownloadUrl": false,
      "entitlement": null,
      "listing": {
        "uid": "77ee88ff-9900-4122-8334-455667788990",
        "title": "Unity Only Shader Set",
        "listingType": "material",
        "publisher": { "sellerName": "Shader Forge" },
        "assetFormats": [
          { "assetFormatType": { "code": "unity", "name": "Unity" } }
        ]
      }
    },
    {
      "uid": "ent-0003",
      "source": "acquired",
      "createdAt": "2025-11-11T07:18:59.266741+00:00",
      "fabUrl": "https://www.fab.com/listings/15675fb3-7afa-401a-9639-49e98e3298ae",
      "canRequestDownloadUrl": true,
      "studio": null,
      "listing": {
        "uid": "15675fb3-7afa-401a-9639-49e98e3298ae",
        "title": "Megaplants: European Aspen",
        "listingType": "3d-model",
        "isActiveInLive": false,
        "assetFormats": [],
        "thumbnails": [],
        "publisher": { "sellerName": "Quixel Megascans Gamedev" }
      }
    },
    {
      "uid": "ent-0004",
      "source": "acquired",
      "createdAt": "2026-02-02T11:00:00Z"
    }
  ],
  "cursors": { "next": null, "previous": null },
  "next": null,
  "previous": null,
  "aggregations": null
}
)JSON");

	/** Shaped after a download-info response for the Unreal format: one manifest for one engine version. */
	const FString UnrealDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "namespace": "89efe5924d3d467c839449ab6ab52e7f",
  "downloadInfo": [
    {
      "type": "manifest",
      "assetFormat": "unreal-engine",
      "artifactId": "MyPackV2_5.6",
      "buildVersion": "1.2.0-Windows",
      "downloadUrl": "https://cdn.example/Builds/Org/MyPack.manifest?sig=1",
      "distributionPointBaseUrls": [ "https://cdn-a.example/Builds/Org", "https://cdn-b.example/Builds/Org" ],
      "expires": "2026-09-25T14:05:00Z"
    }
  ]
}
)JSON");

	/** A glb listing, which resolves to one signed file per entry and no CDN roots. */
	const FString GlbDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "namespace": "89efe5924d3d467c839449ab6ab52e7f",
  "downloadInfo": [
    {
      "type": "binary",
      "assetFormat": "glb",
      "artifactId": "3b1f0c9e2a8d4f6b9c7e1a2b3c4d5e6f",
      "buildVersion": "1",
      "downloadUrl": "https://cdn.example/files/low.glb?sig=1",
      "distributionPointBaseUrls": [],
      "expires": "2026-09-25T14:05:00Z"
    },
    {
      "type": "binary",
      "assetFormat": "glb",
      "artifactId": "9a7e5d3c1b0f4e2d8c6a4b2e0f1d3c5a",
      "buildVersion": "1",
      "downloadUrl": "https://cdn.example/files/high.glb?sig=2",
      "distributionPointBaseUrls": [],
      "expires": "2026-09-25T14:05:00Z"
    }
  ]
}
)JSON");

	/** A manifest whose download locations are not https, which must not reach the download layer. */
	const FString InsecureManifestDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "downloadInfo": [
    {
      "type": "manifest",
      "assetFormat": "unreal-engine",
      "downloadUrl": "http://internal.example/Builds/a.manifest",
      "distributionPointBaseUrls": [ "http://internal.example/Builds/CloudDir" ]
    }
  ]
}
)JSON");

	/** An acceptable manifest url whose only CDN root is not https, leaving nothing to fetch chunks from. */
	const FString MixedSchemeManifestDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "downloadInfo": [
    {
      "type": "manifest",
      "assetFormat": "unreal-engine",
      "downloadUrl": "https://cdn.example/Builds/a.manifest?sig=1",
      "distributionPointBaseUrls": [ "http://internal.example/Builds/CloudDir" ]
    }
  ]
}
)JSON");

	/** Two glb files, the second over plaintext. */
	const FString PartlyInsecureGlbDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "downloadInfo": [
    { "type": "binary", "assetFormat": "glb", "downloadUrl": "https://cdn.example/files/low.glb?sig=1" },
    { "type": "binary", "assetFormat": "glb", "downloadUrl": "http://cdn.example/files/high.glb?sig=2" }
  ]
}
)JSON");

	/** A file on the internal build share, which only Gamedev serves. */
	const FString InternalShareDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "downloadInfo": [
    { "type": "binary", "assetFormat": "glb", "downloadUrl": "\\\\epicgames.net\\Builds\\Fab\\Rock.glb" }
  ]
}
)JSON");

	/** A UNC path on a host whose name only begins with the internal share's. */
	const FString LookalikeShareDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "downloadInfo": [
    { "type": "binary", "assetFormat": "glb", "downloadUrl": "\\\\epicgames.net.example.com\\Builds\\Fab\\Rock.glb" }
  ]
}
)JSON");

	/** A manifest on the internal build share whose only CDN root is on the share too. */
	const FString InternalShareManifestDownloadInfoJson = TEXT(R"JSON(
{
  "itemId": "8f3c0a1b2c3d4e5f60718293a4b5c6d7",
  "downloadInfo": [
    {
      "type": "manifest",
      "assetFormat": "unreal-engine",
      "downloadUrl": "\\\\epicgames.net\\Builds\\Fab\\Temple\\a.manifest",
      "distributionPointBaseUrls": [ "\\\\epicgames.net\\Builds\\Fab\\Temple\\CloudDir" ]
    }
  ]
}
)JSON");
}

BEGIN_DEFINE_SPEC(FFabCatalogParserSpec, "FabToolset.CatalogParser", CatalogParserTestFlags)
	FFabCatalogPage SearchPage;
	FFabOwnedListingPage LibraryPage;

	/**
	 * The fixture listing with this title, having already failed the test if there is none.
	 *
	 * The guarded form TestFalse(Listing && Listing->Thing) passes when Listing is null, so a renamed
	 * fixture entry would turn assertions green rather than red.
	 */
	const FFabCatalogListing* RequireListing(const FString& Title);
	const FFabOwnedListing* RequireOwned(const FString& Title);
END_DEFINE_SPEC(FFabCatalogParserSpec)

const FFabCatalogListing* FFabCatalogParserSpec::RequireListing(const FString& Title)
{
	const FFabCatalogListing* Listing = SearchPage.Listings.FindByPredicate(
		[&Title](const FFabCatalogListing& Candidate) { return Candidate.Title == Title; });

	if (!Listing)
	{
		AddError(FString::Printf(TEXT("Fixture listing '%s' was not parsed."), *Title));
	}

	return Listing;
}

const FFabOwnedListing* FFabCatalogParserSpec::RequireOwned(const FString& Title)
{
	const FFabOwnedListing* Owned = LibraryPage.Listings.FindByPredicate(
		[&Title](const FFabOwnedListing& Candidate) { return Candidate.Title == Title; });

	if (!Owned)
	{
		AddError(FString::Printf(TEXT("Fixture entitlement '%s' was not parsed."), *Title));
	}

	return Owned;
}

void FFabCatalogParserSpec::Define()
{
	BeforeEach([this]()
	{
		SearchPage = FFabCatalogPage();
		LibraryPage = FFabOwnedListingPage();

		FString ParseError;
		TestTrue(
			TEXT("search fixture parsed"),
			FabCatalogParser::ParseSearchPage(SearchPageJson, SearchPage, ParseError));
		TestTrue(
			TEXT("library fixture parsed"),
			FabCatalogParser::ParseOwnedListingPage(LibraryPageJson, LibraryPage, ParseError));
	});

	Describe("Catalog search", [this]()
	{
		It("drops a result with no uid", [this]()
		{
			// Two of the three fixture entries have a uid. The third cannot be looked up or
			// installed later, so returning it would offer the caller something it cannot act on.
			TestEqual(TEXT("listing count"), SearchPage.Listings.Num(), 2);
		});

		It("reads the identifying fields", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				TestEqual(TEXT("uid"), Listing->Uid, TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b"));
				TestEqual(TEXT("fab url"), Listing->FabUrl, TEXT("https://www.fab.com/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b"));
				TestEqual(TEXT("listing type"), Listing->ListingType, TEXT("3d-model"));
				TestEqual(TEXT("seller"), Listing->SellerName, TEXT("Stonebridge Studios"));
				TestEqual(TEXT("seller id"), Listing->SellerId, TEXT("s1"));
				TestEqual(TEXT("category"), Listing->CategoryName, TEXT("Environments"));
				TestTrue(TEXT("discounted"), Listing->bIsDiscounted);
			}
		});

		It("reads each license's id and name", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				if (TestEqual(TEXT("license count"), Listing->Licenses.Num(), 2))
				{
					TestEqual(TEXT("first uid"), Listing->Licenses[0].Uid, TEXT("l1"));
					TestEqual(TEXT("first name"), Listing->Licenses[0].Name, TEXT("Personal"));
					TestEqual(TEXT("uid"), Listing->Licenses[1].Uid, TEXT("l2"));
					TestEqual(TEXT("name"), Listing->Licenses[1].Name, TEXT("Professional"));
				}
			}

			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Free Rock Kit")))
			{
				TestTrue(TEXT("no licenses"), Listing->Licenses.IsEmpty());
			}
		});

		It("reads engine support from the Unreal format only", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				const FFabCatalogAssetFormat* const UnrealFormat = FFabCatalogAssetFormat::FindUnrealEngine(Listing->AssetFormats);
				if (!TestNotNull(TEXT("has an Unreal format"), UnrealFormat))
				{
					return;
				}

				TestEqual(TEXT("engine version count"), UnrealFormat->EngineVersions.Num(), 3);
				TestTrue(TEXT("has 5.6"), UnrealFormat->EngineVersions.Contains(TEXT("UE_5.6")));

				// The fbx format in the same fixture entry carries no technicalSpecs. Its absence
				// must not blank the Unreal format's answer.
				TestEqual(TEXT("format count"), Listing->AssetFormats.Num(), 2);
			}
		});

		It("reads the distribution method as reported", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				if (const FFabCatalogAssetFormat* Format = FFabCatalogAssetFormat::FindUnrealEngine(Listing->AssetFormats))
				{
					TestEqual(TEXT("distribution method"), Format->DistributionMethod, TEXT("asset_pack"));
				}
				else
				{
					AddError(TEXT("The Unreal format was not parsed."));
				}
			}
		});

		It("reads the Unreal format's target platforms, and invents none where Fab lists none", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				if (const FFabCatalogAssetFormat* Format = FFabCatalogAssetFormat::FindUnrealEngine(Listing->AssetFormats))
				{
					TestEqual(TEXT("platforms"), Format->TargetPlatforms, TArray<FString>{ TEXT("Windows"), TEXT("Mac") });
				}
				else
				{
					AddError(TEXT("The Unreal format was not parsed."));
				}
			}

			// Its specs carry versions and a method but no platforms.
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Free Rock Kit")))
			{
				if (const FFabCatalogAssetFormat* Format = FFabCatalogAssetFormat::FindUnrealEngine(Listing->AssetFormats))
				{
					TestTrue(TEXT("no platforms"), Format->TargetPlatforms.IsEmpty());
				}
				else
				{
					AddError(TEXT("The Unreal format was not parsed."));
				}
			}
		});

		It("reads thumbnails nested inside an images array", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				if (TestEqual(TEXT("thumbnail count"), Listing->Thumbnails.Num(), 2))
				{
					TestEqual(TEXT("first url"), Listing->Thumbnails[0].Url, TEXT("https://media.example/village-thumb.jpg"));
					TestEqual(TEXT("first width"), Listing->Thumbnails[0].Width, 256);
				}
			}
		});

		It("reads a thumbnail carrying the url flat", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Free Rock Kit")))
			{
				if (TestEqual(TEXT("thumbnail count"), Listing->Thumbnails.Num(), 1))
				{
					TestEqual(TEXT("url"), Listing->Thumbnails[0].Url, TEXT("https://media.example/rock.jpg"));
				}
			}
		});

		It("clamps counts and sizes that do not fit an int32", [this]()
		{
			// Casting a double outside the int32 range is undefined, and these numbers come from a
			// body this client does not control.
			TSharedPtr<FJsonObject> ListingJson;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(TEXT(R"JSON(
{ "uid": "abc", "title": "Out Of Range",
  "ratings": { "averageRating": 4.5, "total": 1e12 },
  "thumbnails": [ { "url": "https://media.example/x.jpg", "width": 1e12, "height": -5 } ] }
)JSON"));
			if (!FJsonSerializer::Deserialize(Reader, ListingJson) || !ListingJson.IsValid())
			{
				AddError(TEXT("The listing fixture was not readable JSON."));
				return;
			}

			const FFabCatalogListing Listing = FabCatalogParser::ParseListing(ListingJson.ToSharedRef());
			TestEqual(TEXT("rating count"), Listing.RatingCount, MAX_int32);
			if (TestEqual(TEXT("thumbnail count"), Listing.Thumbnails.Num(), 1))
			{
				TestEqual(TEXT("width"), Listing.Thumbnails[0].Width, MAX_int32);
				TestEqual(TEXT("height"), Listing.Thumbnails[0].Height, 0);
			}
		});

		It("reads a zero rating as zero ratings", [this]()
		{
			// Nothing has rated this listing. The parser reports the count so a caller can tell
			// that apart from a listing rated badly.
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Free Rock Kit")))
			{
				TestEqual(TEXT("rating count"), Listing->RatingCount, 0);
				TestTrue(TEXT("free"), Listing->bIsFree);
			}
		});

		It("reads isFree as reported: true when at least one license is free", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				TestFalse(TEXT("priced"), Listing->bIsFree);
			}
		});

		It("reads the rating of a rated listing", [this]()
		{
			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				TestEqual(TEXT("average"), Listing->AverageRating, 4.6);
				TestEqual(TEXT("count"), Listing->RatingCount, 128);
			}
		});
	});

	Describe("Pagination", [this]()
	{
		It("prefers the opaque token over the next url", [this]()
		{
			TestEqual(TEXT("cursor"), SearchPage.NextCursor, TEXT("bz0x"));
			TestTrue(TEXT("has more"), SearchPage.HasMore());
		});

		It("lifts the cursor out of the next url when no token is given", [this]()
		{
			// The absolute url names the host the server believes it is on, which behind a proxy is
			// not the host that was called - so the cursor is lifted rather than the url followed.
			const FString NoTokenJson = TEXT(R"JSON(
{
  "results": [],
  "cursors": { "next": null },
  "next": "https://internal.fab.svc/p/agents/listings/search?count=24&cursor=YWJj%2FZGVm&q=x"
}
)JSON");

			FFabCatalogPage Page;
			FString ParseError;
			TestTrue(TEXT("parsed"), FabCatalogParser::ParseSearchPage(NoTokenJson, Page, ParseError));
			TestEqual(TEXT("decoded cursor"), Page.NextCursor, TEXT("YWJj/ZGVm"));
		});

		It("takes the cursor parameter and not one whose name ends in cursor", [this]()
		{
			// A plain search for "cursor=" lands inside prev_cursor= first.
			FFabCatalogPage Page;
			FString ParseError;
			TestTrue(TEXT("parsed"), FabCatalogParser::ParseSearchPage(TEXT(R"JSON(
{ "results": [], "next": "https://internal.fab.svc/p/agents/listings/search?prev_cursor=AAA&cursor=BBB" }
)JSON"), Page, ParseError));
			TestEqual(TEXT("cursor"), Page.NextCursor, TEXT("BBB"));
		});

		It("reports no cursor on the last page", [this]()
		{
			TestTrue(TEXT("cursor empty"), LibraryPage.NextCursor.IsEmpty());
			TestFalse(TEXT("no more"), LibraryPage.HasMore());
		});
	});

	Describe("Listing detail", [this]()
	{
		It("reads the descriptive fields", [this]()
		{
			FFabListingDetail Detail;
			FString ParseError;
			TestTrue(TEXT("parsed"), FabCatalogParser::ParseListingDetail(ListingDetailJson, Detail, ParseError));

			TestEqual(TEXT("uid"), Detail.Uid, TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b"));
			TestEqual(TEXT("seller"), Detail.SellerName, TEXT("Stonebridge Studios"));
			TestEqual(TEXT("tag count"), Detail.Tags.Num(), 2);
			TestEqual(TEXT("licence count"), Detail.Licenses.Num(), 2);
			TestEqual(TEXT("published"), Detail.PublishedAt, TEXT("2025-11-02T09:14:00Z"));
			TestEqual(TEXT("fab url"), Detail.FabUrl, TEXT("https://www.fab.com/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b"));
			TestTrue(TEXT("ai training forbidden"), Detail.bIsAiForbidden);
			TestFalse(TEXT("not ai generated"), Detail.bIsAiGenerated);
		});

		It("reads every field of each license, and its price when Fab gives one", [this]()
		{
			FFabListingDetail Detail;
			FString ParseError;
			FabCatalogParser::ParseListingDetail(ListingDetailJson, Detail, ParseError);
			if (!TestEqual(TEXT("licence count"), Detail.Licenses.Num(), 2))
			{
				return;
			}

			const FFabListingLicense& Personal = Detail.Licenses[0];
			TestEqual(TEXT("uid"), Personal.Uid, TEXT("l1"));
			TestEqual(TEXT("name"), Personal.Name, TEXT("Personal"));
			TestFalse(TEXT("not free"), Personal.bIsFree);

			if (TestTrue(TEXT("priced"), Personal.Price.IsSet()))
			{
				const FFabLicensePrice& Price = Personal.Price.GetValue();
				TestEqual(TEXT("currency"), Price.CurrencyCode, TEXT("EUR"));
				TestEqual(TEXT("price"), Price.Price, 11.35);
				TestEqual(TEXT("discounted"), Price.DiscountedPrice, 9.08);
				TestEqual(TEXT("discount"), Price.DiscountPercentage.Get(0), 20);
				TestEqual(TEXT("effective discount"), Price.EffectiveDiscountPercentage.Get(0), 13);
				TestEqual(TEXT("lowest prior"), Price.LowestPriorPrice.Get(0.0), 10.5);
				TestEqual(TEXT("sale end"), Price.DiscountEndDate, TEXT("2026-11-03T00:00:00Z"));
			}

			TestFalse(TEXT("priceInfo null"), Detail.Licenses[1].Price.IsSet());
			TestFalse(TEXT("an ordinary sale is not limited-time free"), Detail.bIsLimitedTimeFree);
		});

		It("leaves the sale fields unset when nothing is on sale", [this]()
		{
			FFabListingDetail Detail;
			FString ParseError;
			FabCatalogParser::ParseListingDetail(TEXT(R"JSON({
				"uid": "a1",
				"licenses": [ { "uid": "l1", "name": "Personal", "isFree": false, "priceInfo": {
					"offerId": "o1", "currencyCode": "USD", "price": 4.99, "discountedPrice": 4.99,
					"discountPercentage": null, "effectiveDiscountPercentage": null, "lowestPriorPrice": null,
					"discountStartDate": null, "discountEndDate": null, "vat": 0, "vatRate": 0 } } ]
			})JSON"), Detail, ParseError);

			if (TestEqual(TEXT("licence count"), Detail.Licenses.Num(), 1) && TestTrue(TEXT("priced"), Detail.Licenses[0].Price.IsSet()))
			{
				const FFabLicensePrice& Price = Detail.Licenses[0].Price.GetValue();
				TestEqual(TEXT("price"), Price.Price, 4.99);
				TestFalse(TEXT("no discount"), Price.DiscountPercentage.IsSet());
				TestFalse(TEXT("no effective discount"), Price.EffectiveDiscountPercentage.IsSet());
				TestFalse(TEXT("no lowest prior"), Price.LowestPriorPrice.IsSet());
				TestTrue(TEXT("no sale end"), Price.DiscountEndDate.IsEmpty());
			}
		});

		It("reads a priced license discounted to nothing as limited-time free", [this]()
		{
			// The last is a free license that reports a zero discountedPrice as well, and is free for good.
			const auto Parse = [this](const FString& License)
			{
				FFabListingDetail Detail;
				FString ParseError;
				TestTrue(TEXT("parsed"), FabCatalogParser::ParseListingDetail(
					FString::Printf(TEXT(R"JSON({ "uid": "a1", "isFree": false, "licenses": [ %ls ] })JSON"), *License),
					Detail,
					ParseError));
				return Detail;
			};

			const FFabListingDetail Limited = Parse(TEXT(R"JSON({ "uid": "l1", "name": "Personal", "isFree": false, "priceInfo": {
				"currencyCode": "USD", "price": 99.99, "discountedPrice": 0.0, "effectiveDiscountPercentage": 100,
				"discountEndDate": "2026-10-20T13:59:00Z" } })JSON"));
			TestTrue(TEXT("limited-time free"), Limited.bIsLimitedTimeFree);
			TestEqual(TEXT("ends"), Limited.LimitedTimeFreeUntil, TEXT("2026-10-20T13:59:00Z"));
			TestFalse(TEXT("not free for good"), Limited.bIsFree);

			const FFabListingDetail Sale = Parse(TEXT(R"JSON({ "uid": "l1", "name": "Personal", "isFree": false, "priceInfo": {
				"currencyCode": "USD", "price": 99.99, "discountedPrice": 49.99 } })JSON"));
			TestFalse(TEXT("ordinary sale"), Sale.bIsLimitedTimeFree);

			const FFabListingDetail FreeLicense = Parse(TEXT(R"JSON({ "uid": "l1", "name": "Personal", "isFree": true, "priceInfo": {
				"currencyCode": "USD", "price": 0.0, "discountedPrice": 0.0, "discountEndDate": "2026-10-18T03:59:59Z" } })JSON"));
			TestFalse(TEXT("free license"), FreeLicense.bIsLimitedTimeFree);
			TestTrue(TEXT("no end date"), FreeLicense.LimitedTimeFreeUntil.IsEmpty());
		});

		It("reads a missing or null discountedPrice as no discount, not as a discount to nothing", [this]()
		{
			for (const TCHAR* const PriceInfo : { TEXT(R"JSON("price": 99.99)JSON"), TEXT(R"JSON("price": 99.99, "discountedPrice": null)JSON") })
			{
				FFabListingDetail Detail;
				FString ParseError;
				FabCatalogParser::ParseListingDetail(FString::Printf(
					TEXT(R"JSON({ "uid": "a1", "licenses": [ { "uid": "l1", "name": "Personal", "isFree": false, "priceInfo": { %ls } } ] })JSON"),
					PriceInfo), Detail, ParseError);

				TestFalse(PriceInfo, Detail.bIsLimitedTimeFree);
				if (TestEqual(TEXT("licence count"), Detail.Licenses.Num(), 1) && TestTrue(TEXT("priced"), Detail.Licenses[0].Price.IsSet()))
				{
					TestEqual(PriceInfo, Detail.Licenses[0].Price->DiscountedPrice, 99.99);
				}
			}
		});

		It("reads a priceInfo without a price as unpriced, not as costing nothing", [this]()
		{
			for (const TCHAR* const PriceInfo : { TEXT(R"JSON("currencyCode": "USD")JSON"), TEXT(R"JSON("currencyCode": "USD", "price": null)JSON") })
			{
				FFabListingDetail Detail;
				FString ParseError;
				FabCatalogParser::ParseListingDetail(FString::Printf(
					TEXT(R"JSON({ "uid": "a1", "licenses": [ { "uid": "l1", "name": "Personal", "isFree": false, "priceInfo": { %ls } } ] })JSON"),
					PriceInfo), Detail, ParseError);

				if (TestEqual(TEXT("licence count"), Detail.Licenses.Num(), 1))
				{
					TestFalse(PriceInfo, Detail.Licenses[0].Price.IsSet());
				}
			}
		});

		It("reports format codes but no engine versions from a deployment without technicalSpecs", [this]()
		{
			// The older route carries assetFormatType and containsPack, and no technicalSpecs at all.
			// This is why a caller that needs engine versions keeps them from the search hit too.
			FFabListingDetail Detail;
			FString ParseError;
			FabCatalogParser::ParseListingDetail(ListingDetailJson, Detail, ParseError);

			TestEqual(TEXT("format count"), Detail.AssetFormatCodes.Num(), 2);
			TestTrue(TEXT("has unreal"), Detail.AssetFormatCodes.Contains(TEXT("unreal-engine")));

			// The whole formats are kept, with nothing filled in for what the route left out.
			if (!TestEqual(TEXT("whole formats"), Detail.AssetFormats.Num(), 2))
			{
				return;
			}

			const FFabCatalogAssetFormat* const Unreal = FFabCatalogAssetFormat::FindUnrealEngine(Detail.AssetFormats);
			if (TestNotNull(TEXT("unreal format"), Unreal))
			{
				TestTrue(TEXT("no versions invented"), Unreal->EngineVersions.IsEmpty());
				TestTrue(TEXT("no platforms invented"), Unreal->TargetPlatforms.IsEmpty());
				TestTrue(TEXT("no method invented"), Unreal->DistributionMethod.IsEmpty());
			}
		});

		It("keeps each format's technicalSpecs where the detail route reports them", [this]()
		{
			FFabListingDetail Detail;
			FString ParseError;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseListingDetail(ListingDetailWithSpecsJson, Detail, ParseError)))
			{
				AddError(ParseError);
				return;
			}

			// The codes stay as they were, for the callers that read only those.
			TestEqual(TEXT("codes"), Detail.AssetFormatCodes,
				TArray<FString>{ TEXT("unreal-engine"), TEXT("metahuman"), TEXT("fbx") });
			if (!TestEqual(TEXT("whole formats"), Detail.AssetFormats.Num(), 3))
			{
				return;
			}

			const FFabCatalogAssetFormat& Unreal = Detail.AssetFormats[0];
			// Sensitive, because FFabEngineVersion::Parse reads the UE_ prefix only as written.
			TestEqualSensitive(TEXT("unreal versions"), FString::Join(Unreal.EngineVersions, TEXT(",")), TEXT("UE_5.4,UE_5.5,UE_5.6"));
			TestEqual(TEXT("unreal platforms"), Unreal.TargetPlatforms, TArray<FString>{ TEXT("Windows"), TEXT("Mac"), TEXT("Linux") });
			TestEqual(TEXT("unreal method"), Unreal.DistributionMethod, TEXT("asset_pack"));

			// MetaHuman reads its own version key, and not the Unreal platform key it happens to carry.
			const FFabCatalogAssetFormat& MetaHuman = Detail.AssetFormats[1];
			TestEqualSensitive(TEXT("metahuman versions"), FString::Join(MetaHuman.EngineVersions, TEXT(",")), TEXT("UE_5.6"));
			TestTrue(TEXT("metahuman takes no unreal platforms"), MetaHuman.TargetPlatforms.IsEmpty());

			// technicalSpecs null is read as unreported.
			const FFabCatalogAssetFormat& Fbx = Detail.AssetFormats[2];
			TestEqual(TEXT("fbx code"), Fbx.Code, TEXT("fbx"));
			TestTrue(TEXT("fbx no versions"), Fbx.EngineVersions.IsEmpty());
			TestTrue(TEXT("fbx no platforms"), Fbx.TargetPlatforms.IsEmpty());
		});

		It("reads null or missing spec lists as unreported", [this]()
		{
			FFabListingDetail Detail;
			FString ParseError;
			TestTrue(TEXT("parsed"), FabCatalogParser::ParseListingDetail(TEXT(R"JSON({ "uid": "a1", "assetFormats": [
				{ "assetFormatType": { "code": "unreal-engine" }, "technicalSpecs": {
					"unrealEngineEngineVersions": null, "unrealEngineTargetPlatforms": null, "unrealEngineDistributionMethod": null } },
				{ "assetFormatType": { "code": "glb" } }
			] })JSON"), Detail, ParseError));

			if (TestEqual(TEXT("formats"), Detail.AssetFormats.Num(), 2))
			{
				TestTrue(TEXT("no versions"), Detail.AssetFormats[0].EngineVersions.IsEmpty());
				TestTrue(TEXT("no platforms"), Detail.AssetFormats[0].TargetPlatforms.IsEmpty());
				TestTrue(TEXT("no method"), Detail.AssetFormats[0].DistributionMethod.IsEmpty());
				TestEqual(TEXT("glb kept"), Detail.AssetFormats[1].Code, TEXT("glb"));
			}
		});

		It("fails a body that describes no listing", [this]()
		{
			FFabListingDetail Detail;
			FString ParseError;
			TestFalse(
				TEXT("rejected"),
				FabCatalogParser::ParseListingDetail(TEXT(R"JSON({"detail":"Not found."})JSON"), Detail, ParseError));
			TestFalse(TEXT("error set"), ParseError.IsEmpty());
		});
	});

	Describe("Library search", [this]()
	{
		It("drops an entitlement with no listing", [this]()
		{
			// The outer object is the entitlement; everything naming the thing owned is nested. An
			// entry with no listing describes ownership of something this client cannot name.
			TestEqual(TEXT("entitlement count"), LibraryPage.Listings.Num(), 3);
		});

		It("keeps the entitlement and listing ids apart", [this]()
		{
			// Two different identifiers that a single "uid" field would conflate. Only the listing
			// one keys listing detail and download-info.
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Medieval Village Pack")))
			{
				TestEqual(TEXT("listing uid"), Owned->ListingUid, TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b"));
				TestEqual(TEXT("source"), Owned->Source, TEXT("purchase"));
				TestEqual(TEXT("added"), Owned->CreatedAt, TEXT("2026-01-14T18:22:10Z"));
				TestTrue(TEXT("downloadable"), Owned->bCanRequestDownloadUrl);
			}
		});

		It("reads the seller from the nested listing's publisher", [this]()
		{
			// A library entry's listing names its seller under publisher, where a search result uses
			// user. Reading only one would blank the seller on every result of the other route.
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Medieval Village Pack")))
			{
				TestEqual(TEXT("seller"), Owned->SellerName, TEXT("Stonebridge Studios"));
			}
		});

		It("reads the seller id and license slugs the library filters take", [this]()
		{
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Medieval Village Pack")))
			{
				TestEqual(TEXT("seller id"), Owned->SellerId, TEXT("s1"));
				TestEqual(TEXT("license slugs"), Owned->LicenseSlugs, TArray<FString>{ TEXT("professional") });
			}

			// The route serializes a missing entitlement as null rather than leaving it out.
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Unity Only Shader Set")))
			{
				TestTrue(TEXT("no license slugs"), Owned->LicenseSlugs.IsEmpty());
				TestTrue(TEXT("no seller id"), Owned->SellerId.IsEmpty());
			}
		});

		It("reads the listing's Fab page from the entry", [this]()
		{
			// On the entry rather than the nested listing, and null for an entry Fab gives no store page.
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Megaplants: European Aspen")))
			{
				TestEqual(TEXT("fab url"), Owned->FabUrl, TEXT("https://www.fab.com/listings/15675fb3-7afa-401a-9639-49e98e3298ae"));
			}

			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Unity Only Shader Set")))
			{
				TestTrue(TEXT("null"), Owned->FabUrl.IsEmpty());
			}
		});

		It("carries what an install needs", [this]()
		{
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Medieval Village Pack")))
			{
				const FFabCatalogAssetFormat* Format = FFabCatalogAssetFormat::FindUnrealEngine(Owned->AssetFormats);
				if (!Format)
				{
					AddError(TEXT("The Unreal format was not parsed."));
					return;
				}

				TestEqual(TEXT("distribution method"), Format->DistributionMethod, TEXT("asset_pack"));
				TestTrue(TEXT("engine version"), Format->EngineVersions.Contains(TEXT("UE_5.6")));
			}
		});

		It("reads whether the listing is still live", [this]()
		{
			// A listing that is no longer live reports no formats, and this is what explains that. An
			// entry that does not say is taken as live, so a missing field never reads as withdrawn.
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Megaplants: European Aspen")))
			{
				TestFalse(TEXT("not live"), Owned->bIsActiveInLive);
				TestEqual(TEXT("no formats"), Owned->AssetFormats.Num(), 0);
			}

			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Unity Only Shader Set")))
			{
				TestTrue(TEXT("live when unstated"), Owned->bIsActiveInLive);
			}
		});

		It("returns formats other than Unreal", [this]()
		{
			if (const FFabOwnedListing* Owned = RequireOwned(TEXT("Unity Only Shader Set")))
			{
				TestNull(TEXT("no unreal format"), FFabCatalogAssetFormat::FindUnrealEngine(Owned->AssetFormats));
				TestEqual(TEXT("format count"), Owned->AssetFormats.Num(), 1);
				TestFalse(TEXT("not downloadable"), Owned->bCanRequestDownloadUrl);
			}
		});
	});

	Describe("Seller search", [this]()
	{
		It("reads each seller's public fields and the cursor, and drops a seller with no id", [this]()
		{
			// The shape the route's own tests assert, plus an entry the filters could not use.
			FFabSellerPage Page;
			FString ParseError;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseSellerPage(TEXT(R"JSON(
{
  "results": [
    { "sellerId": "s-1", "sellerName": "StoneForge", "traderStatus": "trader", "profileUrl": "https://www.fab.com/sellers/StoneForge" },
    { "sellerName": "No Id" },
    "not an object"
  ],
  "cursors": { "next": "dj0x" }
}
)JSON"), Page, ParseError)))
			{
				return;
			}

			if (!TestEqual(TEXT("one seller"), Page.Sellers.Num(), 1))
			{
				return;
			}

			TestEqual(TEXT("sellerId"), Page.Sellers[0].SellerId, TEXT("s-1"));
			TestEqual(TEXT("sellerName"), Page.Sellers[0].SellerName, TEXT("StoneForge"));
			TestEqual(TEXT("traderStatus"), Page.Sellers[0].TraderStatus, TEXT("trader"));
			// Sensitive, because the path of a URL can be case-sensitive.
			TestEqualSensitive(TEXT("profileUrl"), Page.Sellers[0].ProfileUrl, TEXT("https://www.fab.com/sellers/StoneForge"));
			// Sensitive, because Fab must get the cursor back exactly as it sent it.
			TestEqualSensitive(TEXT("cursor"), Page.NextCursor, TEXT("dj0x"));
		});

		It("fails a body with no results list rather than reporting no sellers", [this]()
		{
			FFabSellerPage Page;
			FString ParseError;
			TestFalse(TEXT("not parsed"), FabCatalogParser::ParseSellerPage(TEXT(R"JSON({ "detail": "x" })JSON"), Page, ParseError));
			TestFalse(TEXT("says why"), ParseError.IsEmpty());
		});
	});

	Describe("Megascans", [this]()
	{
		It("marks a listing by its seller uid, whatever the seller is called", [this]()
		{
			// The third entry borrows the name and not the uid, which is all a rename or an impostor
			// can change.
			FFabCatalogPage Page;
			FString ParseError;
			TestTrue(TEXT("parsed"), FabCatalogParser::ParseSearchPage(TEXT(R"JSON({ "results": [
				{ "uid": "a", "user": { "sellerName": "Renamed", "uid": "45ea3429-f62c-4f17-aa15-5bb9dfcd0079" } },
				{ "uid": "b", "user": { "sellerName": "Quixel Megascans Gamedev", "uid": "6abb6089-208e-459d-884f-33a5e495f9dc" } },
				{ "uid": "c", "user": { "sellerName": "Quixel Megascans", "uid": "someone-else" } }
			] })JSON"), Page, ParseError));

			if (TestEqual(TEXT("listing count"), Page.Listings.Num(), 3))
			{
				TestTrue(TEXT("prod uid"), Page.Listings[0].bIsQuixel);
				TestTrue(TEXT("gamedev uid"), Page.Listings[1].bIsQuixel);
				TestFalse(TEXT("name alone"), Page.Listings[2].bIsQuixel);
			}

			if (const FFabCatalogListing* Listing = RequireListing(TEXT("Medieval Village Pack")))
			{
				TestFalse(TEXT("another seller"), Listing->bIsQuixel);
			}
		});

		It("reads the seller uid from library and detail results too", [this]()
		{
			FFabOwnedListingPage Owned;
			FString ParseError;
			TestTrue(TEXT("library parsed"), FabCatalogParser::ParseOwnedListingPage(TEXT(R"JSON({ "results": [
				{ "listing": { "uid": "a", "publisher": { "uid": "6abb6089-208e-459d-884f-33a5e495f9dc" } } }
			] })JSON"), Owned, ParseError));
			TestTrue(TEXT("library entry"), Owned.Listings.Num() == 1 && Owned.Listings[0].bIsQuixel);

			// Shaped after the detail route before EMP-23473, whose user carried a uid and no sellerId.
			FFabListingDetail Detail;
			TestTrue(TEXT("detail parsed"), FabCatalogParser::ParseListingDetail(TEXT(R"JSON({ "uid": "fb31361c-eaea-4f2e-aa0e-7e4badc739dc",
				"user": { "profileUrl": "https://www.fab.com/sellers/Quixel%20Megascans", "sellerName": "Quixel Megascans", "uid": "45ea3429-f62c-4f17-aa15-5bb9dfcd0079" } })JSON"),
				Detail, ParseError));
			TestTrue(TEXT("detail"), Detail.bIsQuixel);
			TestTrue(TEXT("detail named its seller"), Detail.bHasSellerIdentity);
		});

		It("marks a listing by its sellerId where search and detail no longer name the uid", [this]()
		{
			// Shaped after the live search route since EMP-23451, and the detail route since EMP-23473.
			FFabCatalogPage Page;
			FString ParseError;
			TestTrue(TEXT("parsed"), FabCatalogParser::ParseSearchPage(TEXT(R"JSON({ "results": [
				{ "uid": "a", "user": { "sellerName": "Renamed", "sellerId": "o-cbf5bbfdb340d6a839b5520cb31328" } },
				{ "uid": "b", "user": { "sellerName": "Quixel Megascans", "sellerId": "o-someone-else" } },
				{ "uid": "c", "user": { "sellerName": "Quixel Megascans Gamedev", "sellerId": "o-fq2rrm72x6f3ctxv8t8uzeehxd4rwr" } }
			] })JSON"), Page, ParseError));

			if (TestEqual(TEXT("listing count"), Page.Listings.Num(), 3))
			{
				TestTrue(TEXT("prod sellerId named"), Page.Listings[0].bHasSellerIdentity);
				TestTrue(TEXT("prod sellerId"), Page.Listings[0].bIsQuixel);
				TestTrue(TEXT("another sellerId named"), Page.Listings[1].bHasSellerIdentity);
				TestFalse(TEXT("name alone"), Page.Listings[1].bIsQuixel);
				TestTrue(TEXT("gamedev sellerId"), Page.Listings[2].bIsQuixel);
			}

			FFabListingDetail Detail;
			TestTrue(TEXT("detail parsed"), FabCatalogParser::ParseListingDetail(TEXT(R"JSON({ "uid": "fb31361c-eaea-4f2e-aa0e-7e4badc739dc",
				"user": { "profileUrl": "https://www.fab.com/sellers/Quixel%20Megascans", "sellerId": "o-cbf5bbfdb340d6a839b5520cb31328", "sellerName": "Quixel Megascans" } })JSON"),
				Detail, ParseError));
			TestTrue(TEXT("detail named its seller"), Detail.bHasSellerIdentity);
			TestTrue(TEXT("detail"), Detail.bIsQuixel);
		});

		It("tells a seller it was not told about from one that is not Megascans", [this]()
		{
			// Only a seller uid says either way. A missing or null seller, or one without a uid, says nothing,
			// and must not read as "not Megascans".
			FFabCatalogPage Page;
			FString ParseError;
			TestTrue(TEXT("parsed"), FabCatalogParser::ParseSearchPage(TEXT(R"JSON({ "results": [
				{ "uid": "a", "user": null },
				{ "uid": "b" },
				{ "uid": "c", "user": { "sellerName": "Quixel Megascans" } },
				{ "uid": "d", "user": { "uid": null } },
				{ "uid": "e", "user": { "uid": "someone-else" } },
				{ "uid": "f", "user": { "uid": "45ea3429-f62c-4f17-aa15-5bb9dfcd0079" } }
			] })JSON"), Page, ParseError));

			if (TestEqual(TEXT("listing count"), Page.Listings.Num(), 6))
			{
				TestFalse(TEXT("null seller says nothing"), Page.Listings[0].bHasSellerIdentity);
				TestFalse(TEXT("missing seller says nothing"), Page.Listings[1].bHasSellerIdentity);
				TestFalse(TEXT("a name alone says nothing"), Page.Listings[2].bHasSellerIdentity);
				TestFalse(TEXT("null uid says nothing"), Page.Listings[3].bHasSellerIdentity);
				TestFalse(TEXT("and none of them is called Megascans"),
					Page.Listings[0].bIsQuixel || Page.Listings[1].bIsQuixel || Page.Listings[2].bIsQuixel || Page.Listings[3].bIsQuixel);

				TestTrue(TEXT("another seller is named"), Page.Listings[4].bHasSellerIdentity);
				TestFalse(TEXT("as not Megascans"), Page.Listings[4].bIsQuixel);
				TestTrue(TEXT("Megascans is named"), Page.Listings[5].bHasSellerIdentity);
				TestTrue(TEXT("as Megascans"), Page.Listings[5].bIsQuixel);
			}

			FFabOwnedListingPage Owned;
			TestTrue(TEXT("library parsed"), FabCatalogParser::ParseOwnedListingPage(TEXT(R"JSON({ "results": [
				{ "listing": { "uid": "a", "publisher": null } },
				{ "listing": { "uid": "b", "publisher": { "uid": "someone-else" } } }
			] })JSON"), Owned, ParseError));
			if (TestEqual(TEXT("library count"), Owned.Listings.Num(), 2))
			{
				TestFalse(TEXT("null publisher says nothing"), Owned.Listings[0].bHasSellerIdentity);
				TestTrue(TEXT("a publisher uid says"), Owned.Listings[1].bHasSellerIdentity);
				TestFalse(TEXT("not Megascans"), Owned.Listings[1].bIsQuixel);
			}

			FFabListingDetail Detail;
			TestTrue(TEXT("detail parsed"), FabCatalogParser::ParseListingDetail(
				TEXT(R"JSON({ "uid": "fb31361c-eaea-4f2e-aa0e-7e4badc739dc", "user": null })JSON"), Detail, ParseError));
			TestFalse(TEXT("detail without a seller says nothing"), Detail.bHasSellerIdentity);
			TestFalse(TEXT("and is not called Megascans"), Detail.bIsQuixel);
		});
	});

	Describe("Download info", [this]()
	{
		It("takes the manifest url and every CDN root", [this]()
		{
			FFabDownloadInfo Info;
			FString Error;
			if (!FabCatalogParser::ParseDownloadInfo(UnrealDownloadInfoJson, Info, Error))
			{
				AddError(FString::Printf(TEXT("expected success, got: %s"), *Error));
				return;
			}

			TestEqual(TEXT("item id"), Info.ItemId, TEXT("8f3c0a1b2c3d4e5f60718293a4b5c6d7"));
			TestEqual(TEXT("namespace"), Info.Namespace, TEXT("89efe5924d3d467c839449ab6ab52e7f"));

			if (!TestEqual(TEXT("one download"), Info.Downloads.Num(), 1))
			{
				return;
			}

			const FFabResolvedDownload& Download = Info.Downloads[0];
			TestTrue(TEXT("manifest kind"), Download.IsManifest());
			TestEqual(TEXT("file name"), Download.FileName, TEXT("MyPack.manifest"));
			TestEqual(TEXT("artifact"), Download.ArtifactId, TEXT("MyPackV2_5.6"));
			TestTrue(TEXT("manifest url, not a base url"), Download.DownloadUrl.Contains(TEXT(".manifest")));
			TestEqual(TEXT("both CDN roots"), Download.DistributionPointBaseUrls.Num(), 2);
			TestEqual(TEXT("expiry"), Download.ExpiresAt, TEXT("2026-09-25T14:05:00Z"));
		});

		It("resolves every file of a multi-file format", [this]()
		{
			// Parsed through rather than rejected, so that a route that can take these has the
			// files to work from. The kind is what keeps them away from BuildPatchServices, which a
			// flat url and no CDN roots would break.
			FFabDownloadInfo Info;
			FString Error;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseDownloadInfo(GlbDownloadInfoJson, Info, Error)))
			{
				AddError(Error);
				return;
			}

			if (!TestEqual(TEXT("two files"), Info.Downloads.Num(), 2))
			{
				return;
			}

			for (const FFabResolvedDownload& Download : Info.Downloads)
			{
				TestFalse(TEXT("not a manifest"), Download.IsManifest());
				TestEqual(TEXT("format"), Download.AssetFormat, TEXT("glb"));
				TestEqual(TEXT("no cdn roots"), Download.DistributionPointBaseUrls.Num(), 0);
			}

			TestTrue(TEXT("the files themselves"), Info.Downloads[1].DownloadUrl.Contains(TEXT("high.glb")));

			// The only thing that tells the files apart to a person choosing one.
			TestEqual(TEXT("first name"), Info.Downloads[0].FileName, TEXT("low.glb"));
			TestEqual(TEXT("second name"), Info.Downloads[1].FileName, TEXT("high.glb"));
		});

		It("names a file from its url without the query, decoded", [this]()
		{
			FFabDownloadInfo Info;
			FString Error;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseDownloadInfo(TEXT(R"JSON(
{ "itemId": "abc", "downloadInfo": [ { "type": "binary", "downloadUrl": "https://cdn.example/Builds/o/1/Rock%20High.zip?cf_token=1_ab%2Fcd" } ] }
)JSON"), Info, Error)))
			{
				AddError(Error);
				return;
			}

			TestEqual(TEXT("file name"), Info.Downloads[0].FileName, TEXT("Rock High.zip"));
		});

		It("keeps an encoded separator out of the file name", [this]()
		{
			// Decoded before the last segment is taken, so %5C splits the path like a real separator
			// instead of turning up inside the name.
			FFabDownloadInfo Info;
			FString Error;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseDownloadInfo(TEXT(R"JSON(
{ "itemId": "abc", "downloadInfo": [ { "type": "binary", "downloadUrl": "https://cdn.example/a/%2E%2E%5Cevil.glb?sig=1" } ] }
)JSON"), Info, Error)))
			{
				AddError(Error);
				return;
			}

			TestEqual(TEXT("file name"), Info.Downloads[0].FileName, TEXT("evil.glb"));
		});

		It("drops a fragment from the file name", [this]()
		{
			// The extension decides whether the file is importable, and "glb#part" is not one.
			FFabDownloadInfo Info;
			FString Error;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseDownloadInfo(TEXT(R"JSON(
{ "itemId": "abc", "downloadInfo": [ { "type": "binary", "downloadUrl": "https://cdn.example/a/Rock.glb#part" } ] }
)JSON"), Info, Error)))
			{
				AddError(Error);
				return;
			}

			TestEqual(TEXT("file name"), Info.Downloads[0].FileName, TEXT("Rock.glb"));
		});

		It("rejects a download location that is not https", [this]()
		{
			// These urls come from the response body and are handed to the download layer, which
			// resolves file:// among others. A response must not get to choose where the editor
			// reads bytes from.
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"),
				FabCatalogParser::ParseDownloadInfo(InsecureManifestDownloadInfoJson, Info, Error));
			TestEqual(TEXT("nothing taken"), Info.Downloads.Num(), 0);
			TestFalse(TEXT("explains why"), Error.IsEmpty());
		});

		It("rejects a manifest with no usable content source", [this]()
		{
			// The scheme filter can empty the CDN roots while leaving an acceptable manifest url.
			// The install path joins these as the chunk download roots, so an empty list fails deep
			// inside BuildPatchServices instead of here, with nothing to tell the user.
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"),
				FabCatalogParser::ParseDownloadInfo(MixedSchemeManifestDownloadInfoJson, Info, Error));
			TestTrue(TEXT("names the cause"), Error.Contains(TEXT("content source")));
		});

		It("rejects the whole response when one file is not https", [this]()
		{
			// All or nothing. Taking the acceptable file alone would leave the user with part of a
			// multi-file download and no sign of which part is missing.
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"),
				FabCatalogParser::ParseDownloadInfo(PartlyInsecureGlbDownloadInfoJson, Info, Error));
			TestEqual(TEXT("no partial result"), Info.Downloads.Num(), 0);
			TestTrue(TEXT("no item id either"), Info.ItemId.IsEmpty());
		});

		It("rejects the internal share unless the caller allows it", [this]()
		{
			// A UNC path makes Windows connect over SMB and offer the user's NTLM credentials, so
			// https only is the default and Prod never asks for more.
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"),
				FabCatalogParser::ParseDownloadInfo(InternalShareDownloadInfoJson, Info, Error));
			TestEqual(TEXT("nothing taken"), Info.Downloads.Num(), 0);
			TestFalse(TEXT("explains why"), Error.IsEmpty());
		});

		It("takes the internal share when the caller allows it", [this]()
		{
			FFabDownloadInfo Info;
			FString Error;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseDownloadInfo(
				InternalShareDownloadInfoJson, Info, Error, EFabDownloadSources::HttpsAndInternalShare)))
			{
				AddError(Error);
				return;
			}

			if (!TestEqual(TEXT("one file"), Info.Downloads.Num(), 1))
			{
				return;
			}

			TestEqual(TEXT("url kept"), Info.Downloads[0].DownloadUrl, TEXT("\\\\epicgames.net\\Builds\\Fab\\Rock.glb"));
			TestEqual(TEXT("file name"), Info.Downloads[0].FileName, TEXT("Rock.glb"));
		});

		It("rejects a host whose name only begins with the internal share's", [this]()
		{
			// Windows would offer that host the same credentials, and it is outside Epic's control,
			// so the match runs through the separator after the host name.
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"), FabCatalogParser::ParseDownloadInfo(
				LookalikeShareDownloadInfoJson, Info, Error, EFabDownloadSources::HttpsAndInternalShare));
			TestEqual(TEXT("nothing taken"), Info.Downloads.Num(), 0);
		});

		It("rejects CDN roots on the internal share unless the caller allows it", [this]()
		{
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"),
				FabCatalogParser::ParseDownloadInfo(InternalShareManifestDownloadInfoJson, Info, Error));
			TestEqual(TEXT("nothing taken"), Info.Downloads.Num(), 0);
		});

		It("takes CDN roots on the internal share when the caller allows it", [this]()
		{
			// The roots follow the manifest url's rule. Held to https alone, a Gamedev manifest with
			// its chunks on the share would be left with no content source.
			FFabDownloadInfo Info;
			FString Error;
			if (!TestTrue(TEXT("parsed"), FabCatalogParser::ParseDownloadInfo(
				InternalShareManifestDownloadInfoJson, Info, Error, EFabDownloadSources::HttpsAndInternalShare)))
			{
				AddError(Error);
				return;
			}

			if (!TestEqual(TEXT("one manifest"), Info.Downloads.Num(), 1)
				|| !TestEqual(TEXT("one CDN root"), Info.Downloads[0].DistributionPointBaseUrls.Num(), 1))
			{
				return;
			}

			TestEqual(TEXT("root kept"), Info.Downloads[0].DistributionPointBaseUrls[0],
				TEXT("\\\\epicgames.net\\Builds\\Fab\\Temple\\CloudDir"));
		});

		It("rejects a response that names no item", [this]()
		{
			// The install is keyed on the item id, so a download without one cannot be installed
			// even when its url is fine.
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"), FabCatalogParser::ParseDownloadInfo(TEXT(R"JSON(
{ "downloadInfo": [ { "type": "binary", "downloadUrl": "https://cdn.example/x.glb" } ] }
)JSON"), Info, Error));
			TestFalse(TEXT("explains why"), Error.IsEmpty());
		});

		It("rejects an unrecognised download type", [this]()
		{
			// Neither shape, so nothing below knows what to do with it. Named in the message,
			// because a new type from Fab is the likely cause and the value is the whole lead.
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("rejected"), FabCatalogParser::ParseDownloadInfo(
				TEXT(R"({"itemId":"abc","downloadInfo":[{"type":"torrent","downloadUrl":"https://x.example/a"}]})"), Info, Error));
			TestTrue(TEXT("names the type"), Error.Contains(TEXT("torrent")));
		});

		It("rejects an empty or unreadable payload", [this]()
		{
			FFabDownloadInfo Info;
			FString Error;
			TestFalse(TEXT("not json"), FabCatalogParser::ParseDownloadInfo(TEXT("<html>"), Info, Error));
			TestFalse(TEXT("no downloadInfo"), FabCatalogParser::ParseDownloadInfo(TEXT(R"({"itemId":"abc"})"), Info, Error));
			TestFalse(TEXT("empty downloadInfo"), FabCatalogParser::ParseDownloadInfo(TEXT(R"({"itemId":"abc","downloadInfo":[]})"), Info, Error));
		});
	});

	Describe("Engine version selection", [this]()
	{
		It("reads MetaHuman engine versions from their own key", [this]()
		{
			// MetaHuman builds per engine version too, but Fab lists its versions under a key of its
			// own. Reading only the Unreal key would leave every MetaHuman format with none.
			TSharedPtr<FJsonObject> FormatJson;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(TEXT(R"JSON(
{ "assetFormatType": { "code": "metahuman", "name": "MetaHuman" },
  "technicalSpecs": { "technicalDetails": null, "metahumanEngineVersions": [ "UE_5.6", "UE_5.7" ], "metahumanAssetType": "Groom" } }
)JSON"));
			if (!FJsonSerializer::Deserialize(Reader, FormatJson) || !FormatJson.IsValid())
			{
				AddError(TEXT("The format fixture was not readable JSON."));
				return;
			}

			const FFabCatalogAssetFormat Format = FabCatalogParser::ParseAssetFormat(FormatJson.ToSharedRef());
			TestEqual(TEXT("code"), Format.Code, TEXT("metahuman"));
			TestEqual(TEXT("versions"), Format.EngineVersions.Num(), 2);
			TestTrue(TEXT("5.7"), Format.EngineVersions.Contains(TEXT("UE_5.7")));
		});

		It("reads no engine versions for an exchange format", [this]()
		{
			// The schema's specs type lists the Unreal key for every format. A glb that carried it
			// must still read as tied to no engine version, or install options would select or
			// reject it by one.
			TSharedPtr<FJsonObject> FormatJson;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(TEXT(R"JSON(
{ "assetFormatType": { "code": "glb", "name": "glTF Binary" },
  "technicalSpecs": { "unrealEngineEngineVersions": [ "UE_5.6" ] } }
)JSON"));
			if (!FJsonSerializer::Deserialize(Reader, FormatJson) || !FormatJson.IsValid())
			{
				AddError(TEXT("The format fixture was not readable JSON."));
				return;
			}

			const FFabCatalogAssetFormat Format = FabCatalogParser::ParseAssetFormat(FormatJson.ToSharedRef());
			TestEqual(TEXT("code"), Format.Code, TEXT("glb"));
			TestEqual(TEXT("no versions"), Format.EngineVersions.Num(), 0);
		});

		It("parses the UE_major.minor form", [this]()
		{
			const FFabEngineVersion Version = FFabEngineVersion::Parse(TEXT("UE_5.6"));
			TestTrue(TEXT("valid"), Version.IsValid());
			TestEqual(TEXT("major"), Version.Major, 5);
			TestEqual(TEXT("minor"), Version.Minor, 6);
		});

		It("orders numerically rather than lexically", [this]()
		{
			// "UE_5.10" sorts before "UE_5.9" as text.
			TestTrue(TEXT("5.10 after 5.9"),
				FFabEngineVersion::Parse(TEXT("UE_5.10")).IsNewerThan(FFabEngineVersion::Parse(TEXT("UE_5.9"))));
			TestTrue(TEXT("6.0 after 5.9"),
				FFabEngineVersion::Parse(TEXT("UE_6.0")).IsNewerThan(FFabEngineVersion::Parse(TEXT("UE_5.9"))));
		});

		It("rejects other spellings", [this]()
		{
			TestFalse(TEXT("no prefix"), FFabEngineVersion::Parse(TEXT("5.6")).IsValid());
			TestFalse(TEXT("no minor"), FFabEngineVersion::Parse(TEXT("UE_5")).IsValid());
			TestFalse(TEXT("early access"), FFabEngineVersion::Parse(TEXT("UE_5.0EA")).IsValid());
			TestFalse(TEXT("empty"), FFabEngineVersion::Parse(FString()).IsValid());
			TestFalse(TEXT("letters"), FFabEngineVersion::Parse(TEXT("UE_x.y")).IsValid());

			// IsNumeric takes a sign and a decimal point, so each of these once parsed as valid.
			TestFalse(TEXT("patch"), FFabEngineVersion::Parse(TEXT("UE_5.6.1")).IsValid());
			TestFalse(TEXT("sign"), FFabEngineVersion::Parse(TEXT("UE_+5.6")).IsValid());
			TestFalse(TEXT("doubled dot"), FFabEngineVersion::Parse(TEXT("UE_5..6")).IsValid());
			TestFalse(TEXT("trailing dot"), FFabEngineVersion::Parse(TEXT("UE_5.6.")).IsValid());
			TestFalse(TEXT("overflows int32"), FFabEngineVersion::Parse(TEXT("UE_5.4294967299")).IsValid());

			// The same version spelled another way. Accepting it would pass an edited value as one
			// copied unchanged, and Fab would not recognise it.
			TestFalse(TEXT("leading zero in major"), FFabEngineVersion::Parse(TEXT("UE_05.6")).IsValid());
			TestFalse(TEXT("leading zero in minor"), FFabEngineVersion::Parse(TEXT("UE_5.06")).IsValid());
			TestTrue(TEXT("a zero on its own"), FFabEngineVersion::Parse(TEXT("UE_5.0")).IsValid());
		});

		It("picks the newest version the running engine can load", [this]()
		{
			// Listed out of order, as Fab reports them.
			FFabCatalogAssetFormat Format;
			Format.Code = TEXT("unreal-engine");
			Format.EngineVersions = { TEXT("UE_5.4"), TEXT("UE_5.6"), TEXT("UE_5.5") };

			FFabEngineVersion Engine6_0;
			Engine6_0.Major = 6;
			Engine6_0.Minor = 0;

			FFabEngineVersion Engine5_5;
			Engine5_5.Major = 5;
			Engine5_5.Minor = 5;

			TestEqual(TEXT("all older than the editor"), Format.SelectInstallEngineVersion(Engine6_0), TEXT("UE_5.6"));
			TestEqual(TEXT("exact match wins over newer"), Format.SelectInstallEngineVersion(Engine5_5), TEXT("UE_5.5"));
		});

		It("selects nothing when every version is newer than the running engine", [this]()
		{
			// Content saved by a newer engine does not load in an older one, so falling back to the
			// newest listed version would install something the editor then fails to open.
			FFabCatalogAssetFormat Format;
			Format.EngineVersions = { TEXT("UE_5.6"), TEXT("UE_5.7") };

			FFabEngineVersion Engine5_5;
			Engine5_5.Major = 5;
			Engine5_5.Minor = 5;

			TestTrue(TEXT("nothing selected"), Format.SelectInstallEngineVersion(Engine5_5).IsEmpty());
		});

		It("skips spellings it cannot parse", [this]()
		{
			FFabCatalogAssetFormat Format;
			Format.EngineVersions = { TEXT("UE_5.0EA"), TEXT("UE_5.3") };

			FFabEngineVersion Engine6_0;
			Engine6_0.Major = 6;
			Engine6_0.Minor = 0;

			TestEqual(TEXT("the parseable one"), Format.SelectInstallEngineVersion(Engine6_0), TEXT("UE_5.3"));
		});
	});

	Describe("Error bodies", [this]()
	{
		It("reads the detail message out of a JSON error", [this]()
		{
			// The gate being off and a listing not existing are the same 404. The body is the only
			// thing that separates them, so it has to survive as far as the caller.
			TestEqual(
				TEXT("detail"),
				FabCatalogParser::ParseErrorDetail(TEXT(R"JSON({"detail":"Not found."})JSON")),
				TEXT("Not found."));
		});

		It("names the rejected parameter in a validation error", [this]()
		{
			// The shape a 400 takes: the message nests under the parameter it is about, and the
			// parameter is the half a caller needs to correct the request.
			const FString Detail = FabCatalogParser::ParseErrorDetail(TEXT(R"JSON(
{"detail":{"minUnrealEngineVersion":["UE_9.9 is not a valid Unreal Engine version"]}}
)JSON"));

			TestTrue(TEXT("parameter named"), Detail.Contains(TEXT("minUnrealEngineVersion")));
			TestTrue(TEXT("message kept"), Detail.Contains(TEXT("is not a valid Unreal Engine version")));
		});

		It("falls back to message when the detail object holds no text", [this]()
		{
			// A detail object can hold only nested objects. Stopping there would lose the message
			// beside it, which may be the only thing that tells the feature gate from a miss.
			TestEqual(
				TEXT("message"),
				FabCatalogParser::ParseErrorDetail(TEXT(R"JSON({"detail":{"x":{"y":1}},"message":"agents API not enabled"})JSON")),
				TEXT("agents API not enabled"));
		});

		It("recognises a refusal naming the EULA to accept, and only that one", [this]()
		{
			TestEqual(
				TEXT("eula"),
				FabCatalogParser::ParseEulaRefusal(
					TEXT(R"JSON({"detail":"You must accept the UEM EULA (https://www.unrealengine.com/eula/content) before downloading."})JSON")),
				TEXT("You must accept the UEM EULA (https://www.unrealengine.com/eula/content) before downloading."));
			TestTrue(
				TEXT("another refusal"),
				FabCatalogParser::ParseEulaRefusal(TEXT(R"JSON({"detail":"Mature content hidden for user"})JSON")).IsEmpty());
			TestTrue(
				TEXT("not json"),
				FabCatalogParser::ParseEulaRefusal(TEXT("<html><body>EULA</body></html>")).IsEmpty());
		});

		It("recognises a refusal naming either agreement by its legal name, and keeps its link", [this]()
		{
			const FString FabAgreement = TEXT(
				"You must accept the Fab End User License Agreement (https://www.fab.com/eula) before downloading.");
			TestEqual(TEXT("fab end user license agreement"),
				FabCatalogParser::ParseEulaRefusal(FString::Printf(TEXT(R"JSON({"detail":"%ls"})JSON"), *FabAgreement)),
				FabAgreement);

			const FString ContentAgreement = TEXT(
				"You must accept the Epic Content License Agreement (https://www.unrealengine.com/eula/content) before downloading.");
			TestEqual(TEXT("epic content license agreement"),
				FabCatalogParser::ParseEulaRefusal(FString::Printf(TEXT(R"JSON({"detail":"%ls"})JSON"), *ContentAgreement)),
				ContentAgreement);

			// The name, however Fab capitalises it.
			TestFalse(TEXT("lower case"),
				FabCatalogParser::ParseEulaRefusal(TEXT(R"JSON({"detail":"Please accept the epic content license agreement first."})JSON")).IsEmpty());

			// And the older acronym, for a Fab acceptance refusal.
			TestFalse(TEXT("fab eula"),
				FabCatalogParser::ParseEulaRefusal(
					TEXT(R"JSON({"detail":"You must accept the Fab EULA (https://www.fab.com/eula) before downloading."})JSON")).IsEmpty());
		});

		It("takes no other refusal for an agreement to accept", [this]()
		{
			// Each of these names a license or a reason, but no agreement. Read as one, the user would be sent
			// to accept something when the refusal was about something else.
			for (const TCHAR* Body : {
				TEXT(R"JSON({"detail":"You do not own a license to this listing."})JSON"),
				TEXT(R"JSON({"detail":"No license grants access to this format."})JSON"),
				TEXT(R"JSON({"detail":"Mature content hidden for user"})JSON"),
				TEXT(R"JSON({"detail":"This listing is not available in your region."})JSON"),
				TEXT(R"JSON({"detail":"This endpoint is currently disabled.","code":"endpoint_disabled"})JSON"),
				TEXT(R"JSON({"detail":"Forbidden"})JSON"),
				TEXT("<html><body>End User License Agreement</body></html>") })
			{
				TestTrue(Body, FabCatalogParser::ParseEulaRefusal(Body).IsEmpty());
			}
		});

		It("recognises a refusal for the caller's region in both of Fab's wordings, and no other refusal", [this]()
		{
			TestEqual(
				TEXT("signed in"),
				FabCatalogParser::ParseRegionRefusal(TEXT(R"JSON({"detail":"This content is unavailable in your region"})JSON")),
				TEXT("This content is unavailable in your region"));
			TestEqual(
				TEXT("signed out, with the Fab link"),
				FabCatalogParser::ParseRegionRefusal(TEXT(
					R"JSON({"detail":"This content is subject to region restrictions. The user may be able to get it from https://www.fab.com/listings/1a0f02a2-46d4-45e2-b76c-e5ab514b3e00"})JSON")),
				TEXT("This content is subject to region restrictions. The user may be able to get it from https://www.fab.com/listings/1a0f02a2-46d4-45e2-b76c-e5ab514b3e00"));
			TestTrue(
				TEXT("eula"),
				FabCatalogParser::ParseRegionRefusal(
					TEXT(R"JSON({"detail":"You must accept the Fab EULA (https://www.fab.com/eula) before downloading."})JSON")).IsEmpty());
			TestTrue(
				TEXT("mature"),
				FabCatalogParser::ParseRegionRefusal(TEXT(R"JSON({"detail":"Mature content hidden for user"})JSON")).IsEmpty());
			TestTrue(
				TEXT("not json"),
				FabCatalogParser::ParseRegionRefusal(TEXT("<html><body>unavailable in your region</body></html>")).IsEmpty());

			// "region" alone is not enough: a refusal about something else can name one.
			TestTrue(
				TEXT("another refusal naming a region"),
				FabCatalogParser::ParseRegionRefusal(TEXT(R"JSON({"detail":"You do not own a license to Region Pack."})JSON")).IsEmpty());
		});

		It("recognises a route Fab switched off by its code, and no other refusal", [this]()
		{
			TestTrue(
				TEXT("switched off"),
				FabCatalogParser::IsEndpointDisabled(
					TEXT(R"JSON({"detail":"This endpoint is currently disabled.","code":"endpoint_disabled"})JSON")));
			// The other 403s carry no code, and the detail alone is not what identifies this one.
			TestFalse(
				TEXT("no code"),
				FabCatalogParser::IsEndpointDisabled(TEXT(R"JSON({"detail":"This endpoint is currently disabled."})JSON")));
			TestFalse(
				TEXT("another code"),
				FabCatalogParser::IsEndpointDisabled(TEXT(R"JSON({"detail":"Not allowed.","code":"permission_denied"})JSON")));
			TestFalse(
				TEXT("not json"),
				FabCatalogParser::IsEndpointDisabled(TEXT("<html><body>endpoint_disabled</body></html>")));
		});

		It("recognises a refusal of mature content, and no other refusal", [this]()
		{
			TestTrue(
				TEXT("mature"),
				FabCatalogParser::IsMatureContentRefusal(TEXT(R"JSON({"detail":"Mature content hidden for user"})JSON")));
			TestFalse(
				TEXT("eula"),
				FabCatalogParser::IsMatureContentRefusal(
					TEXT(R"JSON({"detail":"You must accept the Fab EULA (https://www.fab.com/eula) before downloading."})JSON")));
			TestFalse(
				TEXT("not json"),
				FabCatalogParser::IsMatureContentRefusal(TEXT("<html><body>Mature content hidden for user</body></html>")));
		});

		It("returns nothing for a body that is not JSON", [this]()
		{
			// Usually a proxy or challenge page. A page of markup in a user-facing error says less
			// than saying nothing.
			TestTrue(
				TEXT("empty"),
				FabCatalogParser::ParseErrorDetail(TEXT("<html><body>Access denied</body></html>")).IsEmpty());
		});

		It("fails an unreadable response rather than reporting an empty page", [this]()
		{
			// A body that cannot be read at all must never look like a search that matched nothing.
			FFabCatalogPage Page;
			FString ParseError;
			TestFalse(TEXT("rejected"), FabCatalogParser::ParseSearchPage(TEXT("{not json"), Page, ParseError));
			TestFalse(TEXT("error set"), ParseError.IsEmpty());
			TestEqual(TEXT("no listings"), Page.Listings.Num(), 0);
		});

		It("fails a response with no results list", [this]()
		{
			FFabCatalogPage Page;
			FString ParseError;
			TestFalse(
				TEXT("rejected"),
				FabCatalogParser::ParseSearchPage(TEXT(R"JSON({"cursors":{"next":null}})JSON"), Page, ParseError));
			TestFalse(TEXT("error set"), ParseError.IsEmpty());
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
