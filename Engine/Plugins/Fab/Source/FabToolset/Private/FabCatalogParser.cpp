// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabCatalogParser.h"

#include "Algo/AnyOf.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include <initializer_list>

namespace
{
	FString GetStringField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		FString Value;
		Json->TryGetStringField(Field, Value);
		return Value;
	}

	bool GetBoolField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		bool bValue = false;
		Json->TryGetBoolField(Field, bValue);
		return bValue;
	}

	double GetNumberField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		double Value = 0.0;
		Json->TryGetNumberField(Field, Value);
		return Value;
	}

	/**
	 * A count or a pixel size, which no response reports as negative or fractional.
	 *
	 * Clamped before the cast, because converting a double outside the range of int32 is undefined
	 * and the value comes from a body this client does not control. NaN fails the first comparison
	 * and lands on 0 with the negatives.
	 */
	int32 GetCountField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		const double Value = GetNumberField(Json, Field);
		if (!(Value > 0.0))
		{
			return 0;
		}

		return Value >= static_cast<double>(MAX_int32) ? MAX_int32 : static_cast<int32>(Value);
	}

	/** The named object field, or null when it is absent or is not an object. */
	TSharedPtr<FJsonObject> GetObjectField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (Json->TryGetObjectField(Field, Object) && Object != nullptr)
		{
			return *Object;
		}

		return nullptr;
	}

	/** The first of several field names that is present and non-empty, or empty when none is. */
	FString GetFirstStringField(const TSharedPtr<FJsonObject>& Json, std::initializer_list<const TCHAR*> Fields)
	{
		if (!Json.IsValid())
		{
			return FString();
		}

		for (const TCHAR* Field : Fields)
		{
			FString Value;
			if (Json->TryGetStringField(Field, Value) && !Value.IsEmpty())
			{
				return Value;
			}
		}

		return FString();
	}

	/** Every string in the named array field, skipping entries that are not strings. */
	TArray<FString> GetStringArrayField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		TArray<FString> Values;

		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Json->TryGetArrayField(Field, Array) || Array == nullptr)
		{
			return Values;
		}

		for (const TSharedPtr<FJsonValue>& Element : *Array)
		{
			if (!Element.IsValid())
			{
				continue;
			}

			// Taxonomy arrays carry {name, slug, uid} objects, and version arrays bare strings. Both
			// read as a list of names to a caller, so both are accepted here.
			FString Value;
			if (Element->TryGetString(Value))
			{
				Values.Add(Value);
				continue;
			}

			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Element->TryGetObject(Object) && Object != nullptr)
			{
				const FString Name = GetFirstStringField(*Object, { TEXT("name"), TEXT("slug"), TEXT("path") });
				if (!Name.IsEmpty())
				{
					Values.Add(Name);
				}
			}
		}

		return Values;
	}

	/**
	 * Flattens a thumbnails array into urls with dimensions.
	 *
	 * Each entry is a media object wrapping an images array of sizes. An entry with no images array
	 * is read for a url of its own instead, because a thumbnail that silently fails to parse leaves a
	 * result looking complete while showing nothing.
	 */
	TArray<FFabCatalogThumbnail> ParseThumbnails(const TSharedRef<FJsonObject>& Json)
	{
		TArray<FFabCatalogThumbnail> Thumbnails;

		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Json->TryGetArrayField(TEXT("thumbnails"), Array) || Array == nullptr)
		{
			return Thumbnails;
		}

		auto AddThumbnail = [&Thumbnails](const TSharedPtr<FJsonObject>& Entry)
		{
			const FString Url = GetFirstStringField(Entry, { TEXT("url"), TEXT("mediaUrl") });
			if (Url.IsEmpty())
			{
				return;
			}

			FFabCatalogThumbnail Thumbnail;
			Thumbnail.Url = Url;
			Thumbnail.Width = GetCountField(Entry.ToSharedRef(), TEXT("width"));
			Thumbnail.Height = GetCountField(Entry.ToSharedRef(), TEXT("height"));
			Thumbnails.Add(MoveTemp(Thumbnail));
		};

		for (const TSharedPtr<FJsonValue>& Element : *Array)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!Element.IsValid() || !Element->TryGetObject(Entry) || Entry == nullptr)
			{
				continue;
			}

			const TArray<TSharedPtr<FJsonValue>>* Images = nullptr;
			if ((*Entry)->TryGetArrayField(TEXT("images"), Images) && Images != nullptr)
			{
				for (const TSharedPtr<FJsonValue>& Image : *Images)
				{
					const TSharedPtr<FJsonObject>* ImageObject = nullptr;
					if (Image.IsValid() && Image->TryGetObject(ImageObject) && ImageObject != nullptr)
					{
						AddThumbnail(*ImageObject);
					}
				}

				continue;
			}

			AddThumbnail(*Entry);
		}

		return Thumbnails;
	}

	/** Reads a ratings object into its average and count. */
	void ParseRatings(const TSharedRef<FJsonObject>& Json, double& OutAverage, int32& OutCount)
	{
		const TSharedPtr<FJsonObject> Ratings = GetObjectField(Json, TEXT("ratings"));
		if (!Ratings.IsValid())
		{
			return;
		}

		OutAverage = GetNumberField(Ratings.ToSharedRef(), TEXT("averageRating"));
		OutCount = GetCountField(Ratings.ToSharedRef(), TEXT("total"));
	}

	/** The named number field, unset when it is absent or null. */
	template <typename NumberType>
	TOptional<NumberType> GetOptionalNumberField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		NumberType Value = 0;
		if (Json->TryGetNumberField(Field, Value))
		{
			return Value;
		}

		return {};
	}

	/** The objects in the named array field, skipping entries that are not objects. */
	TArray<TSharedRef<FJsonObject>> GetObjectArrayField(const TSharedRef<FJsonObject>& Json, const FString& Field)
	{
		TArray<TSharedRef<FJsonObject>> Objects;

		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Json->TryGetArrayField(Field, Array) || Array == nullptr)
		{
			return Objects;
		}

		for (const TSharedPtr<FJsonValue>& Element : *Array)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Element.IsValid() && Element->TryGetObject(Object) && Object != nullptr && Object->IsValid())
			{
				Objects.Add(Object->ToSharedRef());
			}
		}

		return Objects;
	}

	/** Reads a search result's licenses, which carry only an id and a name. */
	TArray<FFabCatalogLicense> ParseLicenses(const TSharedRef<FJsonObject>& Json)
	{
		TArray<FFabCatalogLicense> Licenses;

		for (const TSharedRef<FJsonObject>& LicenseJson : GetObjectArrayField(Json, TEXT("licenses")))
		{
			FFabCatalogLicense& License = Licenses.AddDefaulted_GetRef();
			License.Uid = GetStringField(LicenseJson, TEXT("uid"));
			License.Name = GetStringField(LicenseJson, TEXT("name"));
		}

		return Licenses;
	}

	/**
	 * Reads a license's priceInfo, unset when it is null.
	 *
	 * The amounts are in whole units of the currency, as reported - 4.99, not 499.
	 */
	TOptional<FFabLicensePrice> ParseLicensePrice(const TSharedRef<FJsonObject>& LicenseJson)
	{
		const TSharedPtr<FJsonObject> PriceJson = GetObjectField(LicenseJson, TEXT("priceInfo"));
		if (!PriceJson.IsValid())
		{
			return {};
		}

		const TSharedRef<FJsonObject> PriceRef = PriceJson.ToSharedRef();

		// A priceInfo without a price is one Fab could not price, as a null priceInfo is. Read as 0, it
		// would quote a paid license as costing nothing.
		const TOptional<double> Amount = GetOptionalNumberField<double>(PriceRef, TEXT("price"));
		if (!Amount.IsSet())
		{
			return {};
		}

		FFabLicensePrice Price;
		Price.CurrencyCode = GetStringField(PriceRef, TEXT("currencyCode"));
		Price.Price = Amount.GetValue();
		// An unreported discountedPrice is no discount. Read as 0, it would make a priced license limited-time free.
		Price.DiscountedPrice = GetOptionalNumberField<double>(PriceRef, TEXT("discountedPrice")).Get(Price.Price);
		Price.DiscountPercentage = GetOptionalNumberField<int32>(PriceRef, TEXT("discountPercentage"));
		Price.EffectiveDiscountPercentage = GetOptionalNumberField<int32>(PriceRef, TEXT("effectiveDiscountPercentage"));
		Price.LowestPriorPrice = GetOptionalNumberField<double>(PriceRef, TEXT("lowestPriorPrice"));
		Price.DiscountEndDate = GetStringField(PriceRef, TEXT("discountEndDate"));
		return Price;
	}

	/** Reads listing detail's licenses, each with whether it is free and its price. */
	TArray<FFabListingLicense> ParseListingLicenses(const TSharedRef<FJsonObject>& Json)
	{
		TArray<FFabListingLicense> Licenses;

		for (const TSharedRef<FJsonObject>& LicenseJson : GetObjectArrayField(Json, TEXT("licenses")))
		{
			FFabListingLicense& License = Licenses.AddDefaulted_GetRef();
			License.Uid = GetStringField(LicenseJson, TEXT("uid"));
			License.Name = GetStringField(LicenseJson, TEXT("name"));
			License.bIsFree = GetBoolField(LicenseJson, TEXT("isFree"));
			License.Price = ParseLicensePrice(LicenseJson);
		}

		return Licenses;
	}

	/**
	 * The priced license discounted to nothing, as Fab's limited-time free program does, or null.
	 *
	 * A priced one only: a free license reports a zero discountedPrice as well.
	 */
	const FFabListingLicense* FindLimitedTimeFreeLicense(const TArray<FFabListingLicense>& Licenses)
	{
		return Licenses.FindByPredicate([](const FFabListingLicense& License)
		{
			return !License.bIsFree && License.Price.IsSet() && License.Price->Price > 0.0 && License.Price->DiscountedPrice <= 0.0;
		});
	}

	/** A field of the seller. A listing nests the seller under user, a library entry's listing under publisher. */
	FString ParseSellerField(const TSharedRef<FJsonObject>& Json, const TCHAR* Field)
	{
		static const TCHAR* const Containers[] = { TEXT("user"), TEXT("publisher") };

		for (const TCHAR* Container : Containers)
		{
			const FString Value = GetFirstStringField(GetObjectField(Json, Container), { Field });
			if (!Value.IsEmpty())
			{
				return Value;
			}
		}

		return FString();
	}

	FString ParseSellerName(const TSharedRef<FJsonObject>& Json)
	{
		return ParseSellerField(Json, TEXT("sellerName"));
	}

	/**
	 * Whether the seller is Quixel Megascans, or unset when the answer names neither the seller's sellerId
	 * nor its uid - a missing or null seller, or one with neither - and so says nothing either way. Matched
	 * on those ids, which Fab assigns, rather than on the display name, which the seller can change.
	 * Both, because the routes differ: search and detail name the sellerId since EMP-23451 and EMP-23473
	 * dropped the uid, and the library and older deployments name the uid. Each environment has its own
	 * Megascans seller, and every id is matched in either.
	 *
	 * shortcut: the ids are held here because Fab reports no Megascans flag; replace this with that
	 * flag once the /p/agents routes report one.
	 */
	TOptional<bool> ParseQuixelSeller(const TSharedRef<FJsonObject>& Json)
	{
		static const TCHAR* const QuixelSellerIds[] =
		{
			TEXT("o-cbf5bbfdb340d6a839b5520cb31328"), // Prod
			TEXT("o-fq2rrm72x6f3ctxv8t8uzeehxd4rwr"), // Gamedev
		};

		static const TCHAR* const QuixelSellerUids[] =
		{
			TEXT("45ea3429-f62c-4f17-aa15-5bb9dfcd0079"), // Prod
			TEXT("6abb6089-208e-459d-884f-33a5e495f9dc"), // Gamedev
		};

		const FString SellerId = ParseSellerField(Json, TEXT("sellerId"));
		const FString SellerUid = ParseSellerField(Json, TEXT("uid"));
		if (SellerId.IsEmpty() && SellerUid.IsEmpty())
		{
			return {};
		}

		const auto IsAnyOf = [](const FString& Value, TArrayView<const TCHAR* const> Known)
		{
			return !Value.IsEmpty() && Algo::AnyOf(Known, [&Value](const TCHAR* Id) { return Value.Equals(Id, ESearchCase::CaseSensitive); });
		};

		return IsAnyOf(SellerId, QuixelSellerIds) || IsAnyOf(SellerUid, QuixelSellerUids);
	}

	FString ParseCategoryName(const TSharedRef<FJsonObject>& Json)
	{
		return GetFirstStringField(GetObjectField(Json, TEXT("category")), { TEXT("name"), TEXT("path"), TEXT("slug") });
	}

	/** Parses the results array of a shared envelope, or reports why it could not be read. */
	bool ParseEnvelope(
		const FString& ResponseJson,
		TSharedPtr<FJsonObject>& OutEnvelope,
		const TArray<TSharedPtr<FJsonValue>>*& OutResults,
		FString& OutError)
	{
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseJson);
		if (!FJsonSerializer::Deserialize(Reader, OutEnvelope) || !OutEnvelope.IsValid())
		{
			OutError = TEXT("Fab returned a response that could not be read as JSON.");
			return false;
		}

		if (!OutEnvelope->TryGetArrayField(TEXT("results"), OutResults) || OutResults == nullptr)
		{
			OutError = TEXT("Fab's response did not contain a results list.");
			return false;
		}

		return true;
	}

	/**
	 * Whether a download location is one this editor will fetch from.
	 *
	 * These urls come from the response body and are handed to the download layer, which resolves
	 * more schemes than Fab ever serves - FabAssetInstaller's NormalizeDownloadUrl turns an internal
	 * share path into file:// on the same path. Checking the scheme here keeps the response from
	 * choosing where the editor reads bytes from.
	 */
	bool IsHttpsUrl(const FString& Url)
	{
		return Url.StartsWith(TEXT("https://"));
	}

	/** Whether Sources lets the editor fetch from this location: https always, the internal share only when allowed. */
	bool IsAllowedSource(const FString& Url, EFabDownloadSources Sources)
	{
		return IsHttpsUrl(Url)
			|| (Sources == EFabDownloadSources::HttpsAndInternalShare && FabCatalogParser::IsInternalShareUrl(Url));
	}

	/**
	 * The last segment of a url's path, decoded, with the query and fragment dropped: ".../Rock%20High.zip?sig=1" is "Rock High.zip".
	 *
	 * Decoded only after the path is cut from the rest, so an encoded '?' or '#' in the name stays
	 * part of it. Decoded before the segment is taken, so an encoded separator (%2F, %5C) splits the
	 * path like a real one and never reaches the file name.
	 */
	FString GetFileNameFromUrl(const FString& Url)
	{
		int32 PathEnd = 0;
		while (PathEnd < Url.Len() && Url[PathEnd] != TEXT('?') && Url[PathEnd] != TEXT('#'))
		{
			++PathEnd;
		}

		return FPaths::GetCleanFilename(FGenericPlatformHttp::UrlDecode(Url.Left(PathEnd)));
	}

	/** Parses one downloadInfo entry, or reports why the editor will not fetch it. */
	bool ParseDownloadEntry(
		const TSharedRef<FJsonObject>& EntryJson,
		EFabDownloadSources Sources,
		FFabResolvedDownload& OutDownload,
		FString& OutError)
	{
		// Branched on the type rather than on the format. They agree today only because unreal-engine
		// is the sole manifest format; the type is the actual contract.
		const FString Type = GetStringField(EntryJson, TEXT("type"));
		if (Type == TEXT("manifest"))
		{
			OutDownload.Kind = EFabDownloadKind::Manifest;
		}
		else if (Type == TEXT("binary"))
		{
			OutDownload.Kind = EFabDownloadKind::File;
		}
		else
		{
			OutError = FString::Printf(TEXT("Unrecognised download type '%ls' from Fab."), *Type);
			return false;
		}

		OutDownload.ArtifactId = GetStringField(EntryJson, TEXT("artifactId"));
		OutDownload.AssetFormat = GetStringField(EntryJson, TEXT("assetFormat"));
		OutDownload.ExpiresAt = GetStringField(EntryJson, TEXT("expires"));

		// Held to https for both kinds. A file url is signed and fetched directly, so plaintext would
		// put the signature on the wire; a manifest url decides where the chunk list comes from. The
		// internal share is the one exception, and only when the caller allows it.
		FString DownloadUrl = GetStringField(EntryJson, TEXT("downloadUrl"));
		if (!IsAllowedSource(DownloadUrl, Sources))
		{
			OutError = DownloadUrl.IsEmpty()
				? TEXT("Fab returned a download with no url.")
				: TEXT("Fab returned a download location this editor will not fetch from.");
			return false;
		}

		OutDownload.FileName = GetFileNameFromUrl(DownloadUrl);
		OutDownload.DownloadUrl = MoveTemp(DownloadUrl);

		if (!OutDownload.IsManifest())
		{
			return true;
		}

		// The same rule as the manifest url, so that a Gamedev manifest whose chunks sit on the internal
		// share still has somewhere to fetch them from.
		TArray<FString> BaseUrls;
		EntryJson->TryGetStringArrayField(TEXT("distributionPointBaseUrls"), BaseUrls);
		for (FString& BaseUrl : BaseUrls)
		{
			if (IsAllowedSource(BaseUrl, Sources))
			{
				OutDownload.DistributionPointBaseUrls.Add(MoveTemp(BaseUrl));
			}
		}

		if (OutDownload.DistributionPointBaseUrls.IsEmpty())
		{
			// Checked apart from the manifest url, because the scheme filter above can empty this list
			// while leaving an acceptable manifest url. The install path joins these as the chunk
			// download roots, so without one the download fails inside BuildPatchServices rather than
			// here, with nothing to tell the user.
			OutError = TEXT("Fab returned a manifest download with no usable content source.");
			return false;
		}

		return true;
	}
}

bool FabCatalogParser::IsInternalShareUrl(const FString& Url)
{
	return Url.StartsWith(TEXT("\\\\epicgames.net\\"));
}

FString FabCatalogParser::ParseNextCursor(const TSharedRef<FJsonObject>& Envelope)
{
	if (const TSharedPtr<FJsonObject> Cursors = GetObjectField(Envelope, TEXT("cursors")))
	{
		FString Next;
		if (Cursors->TryGetStringField(TEXT("next"), Next) && !Next.IsEmpty())
		{
			return Next;
		}
	}

	FString NextUrl;
	if (!Envelope->TryGetStringField(TEXT("next"), NextUrl) || NextUrl.IsEmpty())
	{
		return FString();
	}

	// Lifted from the url the server built rather than composed here, so the value is still the
	// server's own token - this only reaches past a host that may not be the one that was called.
	// Matched on the whole parameter name, so a prev_cursor in the same url is never taken for it.
	return FGenericPlatformHttp::GetUrlParameter(NextUrl, TEXT("cursor")).Get(FString());
}

FFabCatalogAssetFormat FabCatalogParser::ParseAssetFormat(const TSharedRef<FJsonObject>& FormatJson)
{
	FFabCatalogAssetFormat Format;

	if (const TSharedPtr<FJsonObject> FormatType = GetObjectField(FormatJson, TEXT("assetFormatType")))
	{
		Format.Code = GetStringField(FormatType.ToSharedRef(), TEXT("code"));
		Format.Name = GetStringField(FormatType.ToSharedRef(), TEXT("name"));
	}

	// Absent or null on older deployments of listing detail, which report which formats exist but not
	// what they support. An empty engine-version or platform list here is therefore ordinary and does
	// not mean the format is incompatible with anything.
	if (const TSharedPtr<FJsonObject> Specs = GetObjectField(FormatJson, TEXT("technicalSpecs")))
	{
		const TSharedRef<FJsonObject> SpecsRef = Specs.ToSharedRef();

		// Only the two formats that build per engine version have a list, each under its own key.
		// Read for any other format, an Unreal key in its specs would make an exchange file look
		// tied to an engine version when it is not. The target platforms are the Unreal format's
		// own key too, for the same reason.
		if (Format.IsUnrealEngine())
		{
			Format.EngineVersions = GetStringArrayField(SpecsRef, TEXT("unrealEngineEngineVersions"));
			Format.TargetPlatforms = GetStringArrayField(SpecsRef, TEXT("unrealEngineTargetPlatforms"));
		}
		else if (Format.Code == TEXT("metahuman"))
		{
			Format.EngineVersions = GetStringArrayField(SpecsRef, TEXT("metahumanEngineVersions"));
		}

		Format.DistributionMethod = GetStringField(SpecsRef, TEXT("unrealEngineDistributionMethod"));
	}

	return Format;
}

namespace
{
	/** Every object in a listing's "assetFormats" array, parsed. */
	TArray<FFabCatalogAssetFormat> ParseAssetFormats(const TSharedRef<FJsonObject>& ListingJson)
	{
		TArray<FFabCatalogAssetFormat> Formats;

		const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
		if (ListingJson->TryGetArrayField(TEXT("assetFormats"), Elements) && Elements != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Element : *Elements)
			{
				const TSharedPtr<FJsonObject>* FormatJson = nullptr;
				if (Element.IsValid() && Element->TryGetObject(FormatJson) && FormatJson != nullptr)
				{
					Formats.Add(FabCatalogParser::ParseAssetFormat((*FormatJson).ToSharedRef()));
				}
			}
		}

		return Formats;
	}
}

FFabCatalogListing FabCatalogParser::ParseListing(const TSharedRef<FJsonObject>& ListingJson)
{
	FFabCatalogListing Listing;

	Listing.Uid = GetStringField(ListingJson, TEXT("uid"));
	Listing.Title = GetStringField(ListingJson, TEXT("title"));
	Listing.ListingType = GetStringField(ListingJson, TEXT("listingType"));
	Listing.SellerName = ParseSellerName(ListingJson);
	Listing.SellerId = ParseSellerField(ListingJson, TEXT("sellerId"));
	Listing.CategoryName = ParseCategoryName(ListingJson);
	Listing.FabUrl = GetStringField(ListingJson, TEXT("fabUrl"));

	Listing.bIsFree = GetBoolField(ListingJson, TEXT("isFree"));
	Listing.bIsMature = GetBoolField(ListingJson, TEXT("isMature"));
	Listing.bIsDiscounted = GetBoolField(ListingJson, TEXT("isDiscounted"));

	const TOptional<bool> QuixelSeller = ParseQuixelSeller(ListingJson);
	Listing.bHasSellerIdentity = QuixelSeller.IsSet();
	Listing.bIsQuixel = QuixelSeller.Get(false);

	ParseRatings(ListingJson, Listing.AverageRating, Listing.RatingCount);
	Listing.Licenses = ParseLicenses(ListingJson);
	Listing.Thumbnails = ParseThumbnails(ListingJson);
	Listing.AssetFormats = ParseAssetFormats(ListingJson);

	return Listing;
}

bool FabCatalogParser::ParseSearchPage(const FString& ResponseJson, FFabCatalogPage& OutPage, FString& OutError)
{
	TSharedPtr<FJsonObject> Envelope;
	const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
	if (!ParseEnvelope(ResponseJson, Envelope, Results, OutError))
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Element : *Results)
	{
		const TSharedPtr<FJsonObject>* ListingJson = nullptr;
		if (!Element.IsValid() || !Element->TryGetObject(ListingJson) || ListingJson == nullptr)
		{
			continue;
		}

		FFabCatalogListing Listing = ParseListing((*ListingJson).ToSharedRef());

		// A listing with no uid cannot be looked up or installed later, so it is dropped rather
		// than offered as a result the caller cannot act on.
		if (!Listing.Uid.IsEmpty())
		{
			OutPage.Listings.Add(MoveTemp(Listing));
		}
	}

	OutPage.NextCursor = ParseNextCursor(Envelope.ToSharedRef());
	return true;
}

bool FabCatalogParser::ParseListingDetail(const FString& ResponseJson, FFabListingDetail& OutDetail, FString& OutError)
{
	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseJson);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		OutError = TEXT("Fab returned a response that could not be read as JSON.");
		return false;
	}

	const TSharedRef<FJsonObject> JsonRef = Json.ToSharedRef();

	OutDetail.Uid = GetStringField(JsonRef, TEXT("uid"));
	if (OutDetail.Uid.IsEmpty())
	{
		OutError = TEXT("Fab's response did not describe a listing.");
		return false;
	}

	OutDetail.Title = GetStringField(JsonRef, TEXT("title"));
	OutDetail.Description = GetStringField(JsonRef, TEXT("description"));
	OutDetail.ListingType = GetStringField(JsonRef, TEXT("listingType"));
	OutDetail.SellerName = ParseSellerName(JsonRef);
	OutDetail.CategoryName = ParseCategoryName(JsonRef);

	OutDetail.Tags = GetStringArrayField(JsonRef, TEXT("tags"));
	OutDetail.Licenses = ParseListingLicenses(JsonRef);

	OutDetail.bIsFree = GetBoolField(JsonRef, TEXT("isFree"));
	OutDetail.bIsMature = GetBoolField(JsonRef, TEXT("isMature"));
	OutDetail.bIsAiForbidden = GetBoolField(JsonRef, TEXT("isAiForbidden"));
	OutDetail.bIsAiGenerated = GetBoolField(JsonRef, TEXT("isAiGenerated"));

	const TOptional<bool> QuixelSeller = ParseQuixelSeller(JsonRef);
	OutDetail.bHasSellerIdentity = QuixelSeller.IsSet();
	OutDetail.bIsQuixel = QuixelSeller.Get(false);

	if (const FFabListingLicense* LimitedTimeFree = FindLimitedTimeFreeLicense(OutDetail.Licenses))
	{
		OutDetail.bIsLimitedTimeFree = true;
		OutDetail.LimitedTimeFreeUntil = LimitedTimeFree->Price->DiscountEndDate;
	}

	ParseRatings(JsonRef, OutDetail.AverageRating, OutDetail.RatingCount);
	OutDetail.PublishedAt = GetStringField(JsonRef, TEXT("publishedAt"));
	OutDetail.FabUrl = GetStringField(JsonRef, TEXT("fabUrl"));
	OutDetail.Thumbnails = ParseThumbnails(JsonRef);

	// Kept whole, technicalSpecs and all, where the route reports them. The codes alone are kept as
	// well, for the callers that read only those.
	OutDetail.AssetFormats = ParseAssetFormats(JsonRef);
	for (const FFabCatalogAssetFormat& Format : OutDetail.AssetFormats)
	{
		if (!Format.Code.IsEmpty())
		{
			OutDetail.AssetFormatCodes.Add(Format.Code);
		}
	}

	return true;
}

bool FabCatalogParser::ParseOwnedListingPage(const FString& ResponseJson, FFabOwnedListingPage& OutPage, FString& OutError)
{
	TSharedPtr<FJsonObject> Envelope;
	const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
	if (!ParseEnvelope(ResponseJson, Envelope, Results, OutError))
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Element : *Results)
	{
		const TSharedPtr<FJsonObject>* EntryJson = nullptr;
		if (!Element.IsValid() || !Element->TryGetObject(EntryJson) || EntryJson == nullptr)
		{
			continue;
		}

		const TSharedRef<FJsonObject> EntryRef = (*EntryJson).ToSharedRef();

		FFabOwnedListing Owned;
		Owned.Source = GetStringField(EntryRef, TEXT("source"));
		Owned.CreatedAt = GetStringField(EntryRef, TEXT("createdAt"));
		// On the entry, unlike a search result's: the nested listing carries none.
		Owned.FabUrl = GetStringField(EntryRef, TEXT("fabUrl"));
		Owned.bCanRequestDownloadUrl = GetBoolField(EntryRef, TEXT("canRequestDownloadUrl"));

		// Slugs rather than names, because the license filter matches on slugs. Both levels may be null.
		if (const TSharedPtr<FJsonObject> Entitlement = GetObjectField(EntryRef, TEXT("entitlement")))
		{
			for (const TSharedRef<FJsonObject>& LicenseJson : GetObjectArrayField(Entitlement.ToSharedRef(), TEXT("licenses")))
			{
				const FString Slug = GetStringField(LicenseJson, TEXT("slug"));
				if (!Slug.IsEmpty())
				{
					Owned.LicenseSlugs.Add(Slug);
				}
			}
		}

		// Everything describing the thing itself lives on the nested listing; the outer object is
		// the entitlement. An entry with no listing describes ownership of something this client
		// cannot name, which is not a result worth returning.
		const TSharedPtr<FJsonObject> ListingJson = GetObjectField(EntryRef, TEXT("listing"));
		if (!ListingJson.IsValid())
		{
			continue;
		}

		ListingJson->TryGetBoolField(TEXT("isActiveInLive"), Owned.bIsActiveInLive);

		FFabCatalogListing Listing = ParseListing(ListingJson.ToSharedRef());

		Owned.ListingUid = MoveTemp(Listing.Uid);
		Owned.Title = MoveTemp(Listing.Title);
		Owned.ListingType = MoveTemp(Listing.ListingType);
		Owned.SellerName = MoveTemp(Listing.SellerName);
		Owned.SellerId = MoveTemp(Listing.SellerId);
		Owned.bIsQuixel = Listing.bIsQuixel;
		Owned.bHasSellerIdentity = Listing.bHasSellerIdentity;
		Owned.Thumbnails = MoveTemp(Listing.Thumbnails);
		Owned.AssetFormats = MoveTemp(Listing.AssetFormats);

		if (!Owned.ListingUid.IsEmpty())
		{
			OutPage.Listings.Add(MoveTemp(Owned));
		}
	}

	OutPage.NextCursor = ParseNextCursor(Envelope.ToSharedRef());
	return true;
}

bool FabCatalogParser::ParseSellerPage(const FString& ResponseJson, FFabSellerPage& OutPage, FString& OutError)
{
	TSharedPtr<FJsonObject> Envelope;
	const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
	if (!ParseEnvelope(ResponseJson, Envelope, Results, OutError))
	{
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Element : *Results)
	{
		const TSharedPtr<FJsonObject>* SellerJson = nullptr;
		if (!Element.IsValid() || !Element->TryGetObject(SellerJson) || SellerJson == nullptr)
		{
			continue;
		}

		const TSharedRef<FJsonObject> SellerRef = (*SellerJson).ToSharedRef();

		FFabSeller Seller;
		Seller.SellerId = GetStringField(SellerRef, TEXT("sellerId"));
		Seller.SellerName = GetStringField(SellerRef, TEXT("sellerName"));
		Seller.TraderStatus = GetStringField(SellerRef, TEXT("traderStatus"));
		Seller.ProfileUrl = GetStringField(SellerRef, TEXT("profileUrl"));

		if (!Seller.SellerId.IsEmpty())
		{
			OutPage.Sellers.Add(MoveTemp(Seller));
		}
	}

	OutPage.NextCursor = ParseNextCursor(Envelope.ToSharedRef());
	return true;
}

bool FabCatalogParser::ParseDownloadInfo(
	const FString& ResponseJson,
	FFabDownloadInfo& OutInfo,
	FString& OutError,
	const EFabDownloadSources Sources)
{
	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseJson);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		OutError = TEXT("Fab returned a response that could not be read as JSON.");
		return false;
	}

	const TSharedRef<FJsonObject> JsonRef = Json.ToSharedRef();

	// Built apart from OutInfo and moved in only once every entry has passed, so that a failure
	// never leaves the caller holding the acceptable part of a download.
	FFabDownloadInfo Info;

	// Required: every download-info response names its item, so one that does not is malformed and
	// its urls are not trusted either.
	Info.ItemId = GetStringField(JsonRef, TEXT("itemId"));
	if (Info.ItemId.IsEmpty())
	{
		OutError = TEXT("Fab's download response did not name the item it belongs to.");
		return false;
	}

	Info.Namespace = GetStringField(JsonRef, TEXT("namespace"));

	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!JsonRef->TryGetArrayField(TEXT("downloadInfo"), Entries) || Entries == nullptr || Entries->IsEmpty())
	{
		OutError = TEXT("Fab returned no download for this format.");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Element : *Entries)
	{
		const TSharedPtr<FJsonObject>* EntryJson = nullptr;
		if (!Element.IsValid() || !Element->TryGetObject(EntryJson) || EntryJson == nullptr)
		{
			OutError = TEXT("Fab returned a download entry that could not be read.");
			return false;
		}

		FFabResolvedDownload Download;
		if (!ParseDownloadEntry((*EntryJson).ToSharedRef(), Sources, Download, OutError))
		{
			return false;
		}

		Info.Downloads.Add(MoveTemp(Download));
	}

	OutInfo = MoveTemp(Info);
	return true;
}

FString FabCatalogParser::ParseErrorDetail(const FString& ResponseJson)
{
	if (ResponseJson.IsEmpty())
	{
		return FString();
	}

	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseJson);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		// Not JSON at all, which for these routes usually means a proxy page rather than Fab. The
		// body is not returned in that case: it is HTML, and putting a page of markup into a
		// user-facing error says less than saying nothing.
		return FString();
	}

	// A validation failure nests its messages under the rejected parameter -
	// {"detail":{"minUnrealEngineVersion":["UE_9.9 is not a valid Unreal Engine version"]}} - and
	// the parameter name is the half a caller needs to correct the request.
	if (const TSharedPtr<FJsonObject> FieldErrors = GetObjectField(Json.ToSharedRef(), TEXT("detail")))
	{
		TArray<FString> Parts;
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& FieldError : FieldErrors->Values)
		{
			TArray<FString> Messages;
			if (!FieldErrors->TryGetStringArrayField(FieldError.Key, Messages))
			{
				FString Message;
				if (FieldError.Value.IsValid() && FieldError.Value->TryGetString(Message))
				{
					Messages.Add(MoveTemp(Message));
				}
			}

			if (!Messages.IsEmpty())
			{
				Parts.Add(FString::Printf(TEXT("%ls: %ls"), *FieldError.Key, *FString::Join(Messages, TEXT(" "))));
			}
		}

		// A detail object with no message in it falls through to the other fields rather than
		// ending the search, since the explanation may still be there.
		if (!Parts.IsEmpty())
		{
			return FString::Join(Parts, TEXT("; "));
		}
	}

	return GetFirstStringField(Json, { TEXT("detail"), TEXT("message"), TEXT("error") });
}

FString FabCatalogParser::ParseEulaRefusal(const FString& ResponseJson)
{
	// shortcut: the refusal carries no error code, so it is told apart by its detail naming a license agreement; key on a code if Fab adds one.
	// The names only, never "license" alone: a refusal for a license the account lacks names a license too.
	const FString Detail = ParseErrorDetail(ResponseJson);
	const bool bNamesAgreement =
		Detail.Contains(TEXT("EULA"), ESearchCase::CaseSensitive)
		|| Detail.Contains(TEXT("End User License Agreement"), ESearchCase::IgnoreCase)
		|| Detail.Contains(TEXT("Epic Content License Agreement"), ESearchCase::IgnoreCase);

	return bNamesAgreement ? Detail : FString();
}

FString FabCatalogParser::ParseRegionRefusal(const FString& ResponseJson)
{
	// shortcut: the refusal carries no error code, so it is told apart by its detail's wording; key on a code if Fab adds one.
	// Fab's two phrases only, never "region" alone: another refusal, or a listing's name in one, can say region too.
	const FString Detail = ParseErrorDetail(ResponseJson);
	const bool bIsRegionRefusal =
		Detail.Contains(TEXT("in your region"), ESearchCase::IgnoreCase)
		|| Detail.Contains(TEXT("region restrictions"), ESearchCase::IgnoreCase);

	return bIsRegionRefusal ? Detail : FString();
}

bool FabCatalogParser::IsEndpointDisabled(const FString& ResponseJson)
{
	TSharedPtr<FJsonObject> Json;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseJson);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		return false;
	}

	return GetStringField(Json.ToSharedRef(), TEXT("code")) == TEXT("endpoint_disabled");
}

bool FabCatalogParser::IsMatureContentRefusal(const FString& ResponseJson)
{
	// shortcut: the refusal carries no error code, so it is told apart by its detail text; key on a code if Fab adds one.
	return ParseErrorDetail(ResponseJson) == TEXT("Mature content hidden for user");
}
