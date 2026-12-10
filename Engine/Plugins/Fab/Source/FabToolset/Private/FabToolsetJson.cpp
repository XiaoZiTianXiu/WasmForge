// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabToolsetJson.h"

#include "Algo/AnyOf.h"
#include "Containers/Set.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Misc/Char.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	/**
	 * How much of a caller-supplied title is kept.
	 *
	 * The notification is one line in the editor's corner, so a longer string is cut off on screen
	 * anyway. Bounding it here means the result echoes back what the user will actually read.
	 */
	constexpr int32 MaxDisplayTitleLength = 120;

	/**
	 * How much of a listing description is kept.
	 *
	 * Fab descriptions are seller-written marketing copy and routinely run past ten thousand
	 * characters. All of it would stay in the agent's context for the rest of the conversation, to
	 * answer a question that the first paragraph or two settles.
	 */
	constexpr int32 MaxDescriptionLength = 1500;

	/**
	 * Whether a caller-supplied asset format is one Fab recognises.
	 *
	 * Checked against a list rather than forwarded. A made-up code is not rejected by the search
	 * route - it is ignored, so a typo would come back as an unfiltered result set and be reported
	 * to the user as matching the format they asked about.
	 *
	 * The codes Fab's listings carry, as read off live search responses, and every format the website
	 * library's Formats filter offers.
	 */
	bool IsKnownAssetFormat(const FString& Format)
	{
		static const TCHAR* const KnownFormats[] =
		{
			TEXT("uefn"),
			TEXT("uefn-source"),
			TEXT("unreal-engine"),
			TEXT("unity"),
			TEXT("fbx"),
			TEXT("glb"),
			TEXT("gltf"),
			TEXT("converted-files"),
			TEXT("metahuman"),
			TEXT("blender"),
			TEXT("usd"),
			TEXT("usdz"),
			TEXT("obj"),
			TEXT("maya"),
			TEXT("3ds-max"),
			TEXT("z-brush"),
			TEXT("cinema-4d"),
			TEXT("texture-set"),
			TEXT("additional-files"),
		};

		for (const TCHAR* Known : KnownFormats)
		{
			if (Format.Equals(Known, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}

		return false;
	}

	FString SerializeObject(const TSharedRef<FJsonObject>& Object)
	{
		// Condensed because every byte of a result stays in the agent's context for the rest of the
		// conversation. The default pretty printer's newlines and indentation would spend much of
		// what the caps on entries and descriptions save.
		using FCondensedJsonWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;
		FString Out;
		const TSharedRef<FCondensedJsonWriter> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Object, Writer);
		return Out;
	}

	/** The description, cut at a word boundary when it is too long to emit whole. */
	FString TruncateDescription(const FString& Description, bool& bOutTruncated)
	{
		bOutTruncated = Description.Len() > MaxDescriptionLength;
		if (!bOutTruncated)
		{
			return Description;
		}

		FString Truncated = Description.Left(MaxDescriptionLength);

		// Cut back to whitespace so the text ends on a whole word. A partial word reads as a
		// corrupted value rather than as a shortened one, and a caller relaying it would repeat the
		// fragment. Any whitespace, because descriptions break their paragraphs on newlines.
		const int32 LastBreak = Truncated.FindLastCharByPredicate([](TCHAR Char) { return FChar::IsWhitespace(Char); });
		if (LastBreak > MaxDescriptionLength / 2)
		{
			Truncated.LeftInline(LastBreak);
		}
		else if (StringConv::IsHighSurrogate(Truncated[Truncated.Len() - 1]))
		{
			// No break to cut back to, and the bound fell between the two halves of a surrogate pair.
			Truncated.LeftChopInline(1);
		}

		return Truncated.TrimEnd();
	}

	TArray<TSharedPtr<FJsonValue>> ToJsonStrings(const TArray<FString>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Array;
		Array.Reserve(Values.Num());
		for (const FString& Value : Values)
		{
			Array.Add(MakeShared<FJsonValueString>(Value));
		}

		return Array;
	}

	/** Adds an array field, or nothing at all when there is nothing to say. */
	void AddStringArray(const TSharedRef<FJsonObject>& Json, const FString& Field, const TArray<FString>& Values)
	{
		if (!Values.IsEmpty())
		{
			Json->SetArrayField(Field, ToJsonStrings(Values));
		}
	}

	/**
	 * Adds what a license costs the signed-in user, and the sale when there is one.
	 *
	 * The price and its currency always travel together: it is in the account's currency, so a bare
	 * number would be read in whatever currency the caller assumes. A free license carries no price at
	 * all rather than a zero, which would invite a caller to describe it as reduced to nothing. Tax is
	 * left out: Fab may add it at checkout in some regions.
	 */
	void AddLicensePrice(const TSharedRef<FJsonObject>& Json, const FFabListingLicense& License)
	{
		if (License.bIsFree || !License.Price.IsSet() || License.Price->CurrencyCode.IsEmpty())
		{
			return;
		}

		const FFabLicensePrice& Price = License.Price.GetValue();
		Json->SetNumberField(TEXT("price"), Price.Price);
		Json->SetStringField(TEXT("priceCurrency"), Price.CurrencyCode);

		if (Price.DiscountedPrice < Price.Price)
		{
			Json->SetNumberField(TEXT("discountedPrice"), Price.DiscountedPrice);
		}

		if (Price.DiscountPercentage.IsSet())
		{
			Json->SetNumberField(TEXT("discountPercentage"), Price.DiscountPercentage.GetValue());
		}

		if (Price.EffectiveDiscountPercentage.IsSet())
		{
			Json->SetNumberField(TEXT("effectiveDiscountPercentage"), Price.EffectiveDiscountPercentage.GetValue());
		}

		if (Price.LowestPriorPrice.IsSet())
		{
			Json->SetNumberField(TEXT("lowestPriorPrice"), Price.LowestPriorPrice.GetValue());
		}

		if (!Price.DiscountEndDate.IsEmpty())
		{
			Json->SetStringField(TEXT("discountEndDate"), Price.DiscountEndDate);
		}
	}

	/**
	 * Adds the rating and how many ratings it averages.
	 *
	 * Omitted entirely when nothing has rated the listing. A zero average over zero ratings is not
	 * a bad rating, and emitting it as a number invites exactly that reading.
	 */
	void AddRating(const TSharedRef<FJsonObject>& Json, double Average, int32 Count)
	{
		if (Count <= 0)
		{
			return;
		}

		Json->SetNumberField(TEXT("rating"), Average);
		Json->SetNumberField(TEXT("ratingCount"), Count);
	}

	/** Adds each license's name and id, which is all search reports about them. */
	void AddLicenses(const TSharedRef<FJsonObject>& Json, const TArray<FFabCatalogLicense>& Licenses)
	{
		if (Licenses.IsEmpty())
		{
			return;
		}

		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Licenses.Num());
		for (const FFabCatalogLicense& License : Licenses)
		{
			const TSharedRef<FJsonObject> LicenseJson = MakeShared<FJsonObject>();
			LicenseJson->SetStringField(TEXT("name"), License.Name);
			LicenseJson->SetStringField(TEXT("licenseId"), License.Uid);
			Values.Add(MakeShared<FJsonValueObject>(LicenseJson));
		}

		Json->SetArrayField(TEXT("licenses"), Values);
	}

	/**
	 * Adds each of a listing's licenses with whether it is free and, for a signed-in user, its price.
	 *
	 * Per license because the listing has no single price: Personal and Professional are priced apart,
	 * and one can be free while the other is not.
	 */
	void AddListingLicenses(const TSharedRef<FJsonObject>& Json, const TArray<FFabListingLicense>& Licenses)
	{
		if (Licenses.IsEmpty())
		{
			return;
		}

		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Licenses.Num());
		for (const FFabListingLicense& License : Licenses)
		{
			const TSharedRef<FJsonObject> LicenseJson = MakeShared<FJsonObject>();
			LicenseJson->SetStringField(TEXT("name"), License.Name);
			LicenseJson->SetStringField(TEXT("licenseId"), License.Uid);
			LicenseJson->SetBoolField(TEXT("free"), License.bIsFree);
			AddLicensePrice(LicenseJson, License);
			Values.Add(MakeShared<FJsonValueObject>(LicenseJson));
		}

		Json->SetArrayField(TEXT("licenses"), Values);
	}

	/** Adds the first thumbnail, when there is one. */
	void AddThumbnail(const TSharedRef<FJsonObject>& Json, const TArray<FFabCatalogThumbnail>& Thumbnails)
	{
		// One, not all. A listing carries a gallery's worth, and the rest say nothing a caller can
		// act on that the first does not.
		if (!Thumbnails.IsEmpty())
		{
			Json->SetStringField(TEXT("thumbnailUrl"), Thumbnails[0].Url);
		}
	}

	/**
	 * Adds a search result's thumbnail: a clear image, or for a mature listing a blurred one.
	 *
	 * Fab stores the 144px-wide copy of every image blurred and lists it first, so the first image is never
	 * a clear one. A mature listing gets only that blurred copy, the way the Fab website shows mature content
	 * to an account set to blur it: the route does not say which setting the account has.
	 */
	void AddSearchThumbnail(const TSharedRef<FJsonObject>& Json, const FFabCatalogListing& Listing)
	{
		// THUMBNAIL_BLURRED_SIZES on the Fab backend.
		constexpr int32 BlurredWidth = 144;

		const FFabCatalogThumbnail* const Thumbnail = Listing.Thumbnails.FindByPredicate(
			[bIsMature = Listing.bIsMature](const FFabCatalogThumbnail& Candidate)
			{
				return (Candidate.Width == BlurredWidth) == bIsMature;
			});

		if (Thumbnail)
		{
			Json->SetStringField(TEXT("thumbnailUrl"), Thumbnail->Url);
		}
	}

	/**
	 * Adds the Unreal format's engine support, target platforms and distribution method, each only
	 * when Fab reported it.
	 *
	 * Lifted out of the Unreal format rather than emitted per format, because they only exist there -
	 * the other formats have no engine to be compatible with, and nesting the answer inside an array the
	 * caller then has to search for the right element earns nothing. An empty list is left out rather
	 * than emitted, so that "not reported" cannot be read as "none".
	 */
	void AddUnrealFormatSpecs(const TSharedRef<FJsonObject>& Json, const TArray<FFabCatalogAssetFormat>& Formats)
	{
		const FFabCatalogAssetFormat* const Format = FFabCatalogAssetFormat::FindUnrealEngine(Formats);
		if (!Format)
		{
			return;
		}

		AddStringArray(Json, TEXT("engineVersions"), Format->EngineVersions);
		AddStringArray(Json, TEXT("targetPlatforms"), Format->TargetPlatforms);

		if (!Format->DistributionMethod.IsEmpty())
		{
			Json->SetStringField(TEXT("distributionMethod"), Format->DistributionMethod);
		}
	}

	/** Adds the format codes, and what AddUnrealFormatSpecs adds for an Unreal format. */
	void AddAssetFormats(const TSharedRef<FJsonObject>& Json, const TArray<FFabCatalogAssetFormat>& Formats)
	{
		TArray<FString> Codes;
		Codes.Reserve(Formats.Num());
		for (const FFabCatalogAssetFormat& Format : Formats)
		{
			if (!Format.Code.IsEmpty())
			{
				Codes.Add(Format.Code);
			}
		}

		AddStringArray(Json, TEXT("assetFormats"), Codes);
		AddUnrealFormatSpecs(Json, Formats);
	}

	/** The arguments one install option passes to install_fab_listing, with empty ones left out. */
	TSharedRef<FJsonObject> InstallOptionToJson(const FabToolsetJson::FInstallOption& Option)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("assetFormat"), Option.AssetFormat);

		if (!Option.EngineVersion.IsEmpty())
		{
			Json->SetStringField(TEXT("engineVersion"), Option.EngineVersion);
		}

		if (!Option.DistributionMethod.IsEmpty())
		{
			Json->SetStringField(TEXT("distributionMethod"), Option.DistributionMethod);
		}

		return Json;
	}

	TArray<TSharedPtr<FJsonValue>> InstallOptionsToJson(const TArray<FabToolsetJson::FInstallOption>& Options)
	{
		TArray<TSharedPtr<FJsonValue>> OptionValues;
		OptionValues.Reserve(Options.Num());
		for (const FabToolsetJson::FInstallOption& Option : Options)
		{
			OptionValues.Add(MakeShared<FJsonValueObject>(InstallOptionToJson(Option)));
		}

		return OptionValues;
	}

	TSharedRef<FJsonObject> CatalogListingToJson(const FFabCatalogListing& Listing, const FFabEngineVersion& RunningEngine)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();

		Json->SetStringField(TEXT("listingId"), Listing.Uid);
		Json->SetStringField(TEXT("title"), Listing.Title);
		Json->SetStringField(TEXT("seller"), Listing.SellerName);
		Json->SetStringField(TEXT("listingType"), Listing.ListingType);

		// What the seller filters take, which the name is not.
		if (!Listing.SellerId.IsEmpty())
		{
			Json->SetStringField(TEXT("sellerId"), Listing.SellerId);
		}

		if (!Listing.CategoryName.IsEmpty())
		{
			Json->SetStringField(TEXT("category"), Listing.CategoryName);
		}

		if (!Listing.FabUrl.IsEmpty())
		{
			Json->SetStringField(TEXT("fabUrl"), Listing.FabUrl);
		}

		Json->SetBoolField(TEXT("free"), Listing.bIsFree);

		if (Listing.bIsDiscounted)
		{
			Json->SetBoolField(TEXT("discounted"), true);
		}

		if (Listing.bIsMature)
		{
			Json->SetBoolField(TEXT("mature"), true);
		}

		AddRating(Json, Listing.AverageRating, Listing.RatingCount);
		AddLicenses(Json, Listing.Licenses);
		AddAssetFormats(Json, Listing.AssetFormats);
		AddSearchThumbnail(Json, Listing);

		// The whole arguments rather than format codes: a free listing installs straight from this
		// result, without the user owning it. Emitted even when empty, unlike the other arrays here:
		// "none of these formats installs" is the answer a caller is looking for, and a missing field
		// would leave it guessing.
		FString Reason;
		Json->SetArrayField(TEXT("installOptions"),
			InstallOptionsToJson(FabToolsetJson::GetInstallOptions(Listing.AssetFormats, Listing.bIsQuixel, RunningEngine, Reason)));

		// No owned field. This route does not report ownership, and a false emitted here would be
		// read as one - search_fab_my_library is what answers that question.

		return Json;
	}
}

bool FabToolsetJson::IsSafeIdentifier(const FString& Id)
{
	if (Id.IsEmpty())
	{
		return false;
	}

	if (Id.StartsWith(TEXT("."), ESearchCase::CaseSensitive)
		|| Id.EndsWith(TEXT("."), ESearchCase::CaseSensitive)
		|| Id.Contains(TEXT(".."), ESearchCase::CaseSensitive))
	{
		return false;
	}

	for (const TCHAR Char : Id)
	{
		const bool bAllowed =
			(Char >= TEXT('a') && Char <= TEXT('z'))
			|| (Char >= TEXT('A') && Char <= TEXT('Z'))
			|| (Char >= TEXT('0') && Char <= TEXT('9'))
			|| Char == TEXT('-')
			|| Char == TEXT('_')
			|| Char == TEXT('.');

		if (!bAllowed)
		{
			return false;
		}
	}

	return true;
}

bool FabToolsetJson::IsIsoDate(const FString& Date)
{
	// The length, separators and digits pin the layout, which ParseIso8601 does not: it skips any
	// separator, reads a sign or a space as part of a number, and also takes a time. It still rejects
	// a day the calendar does not have.
	if (Date.Len() != 10)
	{
		return false;
	}

	for (int32 Index = 0; Index < Date.Len(); ++Index)
	{
		const bool bIsSeparator = Index == 4 || Index == 7;
		if (bIsSeparator ? Date[Index] != TEXT('-') : !FChar::IsDigit(Date[Index]))
		{
			return false;
		}
	}

	FDateTime Parsed;
	return FDateTime::ParseIso8601(*Date, Parsed);
}

FString FabToolsetJson::SanitizeDisplayTitle(const FString& Title, const FString& Fallback)
{
	FString Clean;
	Clean.Reserve(MaxDisplayTitleLength);

	for (const TCHAR Char : Title)
	{
		if (Clean.Len() >= MaxDisplayTitleLength)
		{
			break;
		}

		// Turned into spaces rather than kept: the notification is a single line, and a control
		// character or line separator in it renders as a box or silently ends the line. The C0 and
		// C1 ranges are spelled out because FChar::IsControl answers from the platform locale. Other
		// Unicode is kept - unlike an identifier, a title is expected to be in the user's own
		// language, so the ASCII allowlist IsSafeIdentifier uses would be wrong here.
		const bool bIsControl = Char < TEXT(' ') || (Char >= 0x7F && Char <= 0x9F) || FChar::IsLinebreak(Char);
		const TCHAR Next = bIsControl ? TEXT(' ') : Char;

		// A run of whitespace collapses to one space, so a title broken across lines reads as a
		// title rather than as a gap.
		if (Next == TEXT(' ') && Clean.EndsWith(TEXT(" "), ESearchCase::CaseSensitive))
		{
			continue;
		}

		// The last slot would keep half of a surrogate pair and cut the other half.
		if (Clean.Len() == MaxDisplayTitleLength - 1 && StringConv::IsHighSurrogate(Next))
		{
			break;
		}

		Clean.AppendChar(Next);
	}

	Clean.TrimStartAndEndInline();

	// Collapses a title that was only whitespace or only control characters, as well as one that was
	// never supplied. All three leave the install with no name to show.
	return Clean.IsEmpty() ? Fallback : Clean;
}

bool FabToolsetJson::IsInstallableFormat(const FString& AssetFormat)
{
	return GetInstallableFormats().ContainsByPredicate([&AssetFormat](const FString& Installable)
	{
		return AssetFormat.Equals(Installable, ESearchCase::CaseSensitive);
	});
}

FabToolsetJson::EFabInstallKind FabToolsetJson::GetInstallKind(const FString& DistributionMethod)
{
	// Not complete_project: its manifest carries a .uproject, which the pack download refuses.
	if (DistributionMethod.Equals(TEXT("asset_pack"), ESearchCase::IgnoreCase))
	{
		return EFabInstallKind::Content;
	}

	if (DistributionMethod.Equals(TEXT("code_plugin"), ESearchCase::IgnoreCase))
	{
		return EFabInstallKind::Plugin;
	}

	return EFabInstallKind::Unsupported;
}

FString FabToolsetJson::GetImportAssetType(const FString& AssetFormat, const FString& FileName)
{
	if (AssetFormat == TEXT("metahuman"))
	{
		return AssetFormat;
	}

	const bool bIsInterchangeFormat = AssetFormat == TEXT("glb") || AssetFormat == TEXT("gltf") || AssetFormat == TEXT("fbx");
	if (!bIsInterchangeFormat && AssetFormat != TEXT("converted-files"))
	{
		return FString();
	}

	const FString Extension = FPaths::GetExtension(FileName).ToLower();
	if (Extension == TEXT("glb") || Extension == TEXT("gltf") || Extension == TEXT("fbx"))
	{
		return Extension;
	}

	if (Extension == TEXT("zip"))
	{
		// glb, gltf and fbx all select the same Interchange workflow, which finds the model inside the
		// archive itself - so an archive of converted files needs only to be routed to it, and gltf
		// does that as well as either of the others.
		return bIsInterchangeFormat ? AssetFormat : FString(TEXT("gltf"));
	}

	return FString();
}

const TArray<FString>& FabToolsetJson::GetInstallableFormats()
{
	static const TArray<FString> InstallableFormats =
	{
		TEXT("unreal-engine"),
		TEXT("glb"),
		TEXT("gltf"),
		TEXT("fbx"),
		TEXT("converted-files"),
		TEXT("metahuman"),
	};

	return InstallableFormats;
}

bool FabToolsetJson::ResolveAssetFormatFilter(const FString& AssetFormats, TArray<FString>& OutFormats)
{
	OutFormats.Reset();

	TArray<FString> Requested;
	AssetFormats.ParseIntoArray(Requested, TEXT(","), /*InCullEmpty*/ true);
	for (FString& Format : Requested)
	{
		Format.TrimStartAndEndInline();
		Format.ToLowerInline();
		if (Format.IsEmpty())
		{
			continue;
		}

		if (!IsKnownAssetFormat(Format))
		{
			OutFormats.Reset();
			return false;
		}

		OutFormats.AddUnique(Format);

		// Fab's automatic conversion always produces glb and gltf files, but files them under its own
		// converted-files code, so a filter on glb or gltf alone misses every listing that has them
		// only that way.
		if (Format == TEXT("glb") || Format == TEXT("gltf"))
		{
			OutFormats.AddUnique(TEXT("converted-files"));
		}
	}

	return true;
}

TArray<FabToolsetJson::FInstallOption> FabToolsetJson::GetInstallOptions(
	const TArray<FFabCatalogAssetFormat>& Formats,
	bool bIsQuixel,
	const FFabEngineVersion& RunningEngine,
	FString& OutReason)
{
	OutReason.Reset();

	TArray<FInstallOption> Options;
	for (const FFabCatalogAssetFormat& Format : Formats)
	{
		if (!IsInstallableFormat(Format.Code))
		{
			continue;
		}

		FInstallOption Option;
		Option.AssetFormat = Format.Code;

		if (Format.IsUnrealEngine())
		{
			if (GetInstallKind(Format.DistributionMethod) == EFabInstallKind::Unsupported)
			{
				if (Format.DistributionMethod.IsEmpty())
				{
					OutReason = TEXT("Fab reported no distribution method for its Unreal Engine format.");
				}
				else if (Format.DistributionMethod.Equals(TEXT("engine"), ESearchCase::IgnoreCase))
				{
					OutReason = TEXT("Its Unreal Engine format is an engine installation rather than an asset.");
				}
				else if (Format.DistributionMethod.Equals(TEXT("complete_project"), ESearchCase::IgnoreCase))
				{
					OutReason = TEXT("Its Unreal Engine format is a complete project, which is created as a new project rather than added to this one.");
				}
				else
				{
					OutReason = FString::Printf(
						TEXT("install_fab_listing does not install the '%ls' distribution method."), *Format.DistributionMethod);
				}

				continue;
			}

			if (Format.EngineVersions.IsEmpty())
			{
				OutReason = TEXT("Fab reported no engine versions for its Unreal Engine format.");
				continue;
			}

			Option.DistributionMethod = Format.DistributionMethod;
		}

		// MetaHuman builds per engine version as well, but Fab does not always list them. Without a
		// list there is nothing to select from and nothing to rule out, so the format is offered with
		// no version and download-info picks.
		if (!Format.EngineVersions.IsEmpty())
		{
			Option.EngineVersion = Format.SelectInstallEngineVersion(RunningEngine);
			if (Option.EngineVersion.IsEmpty())
			{
				// The selection skips spellings it cannot read as well as builds that are too new, so
				// an empty result alone does not mean every build is newer than this editor.
				const bool bHasReadableVersion = Algo::AnyOf(Format.EngineVersions, [](const FString& Version)
				{
					return FFabEngineVersion::Parse(Version).IsValid();
				});

				if (!bHasReadableVersion && !Format.IsUnrealEngine())
				{
					// Nothing to select from and nothing to rule out, as when Fab lists no versions,
					// so the format is offered with no version and download-info picks.
					Options.Add(MoveTemp(Option));
					continue;
				}

				if (Format.IsUnrealEngine() && !bHasReadableVersion)
				{
					// An Unreal build cannot be requested without a version, so this one has to be
					// skipped - but saying every build is too new would be the opposite of the truth.
					OutReason = FString::Printf(
						TEXT("Fab lists no engine version this editor can read for its Unreal Engine format (%ls)."),
						*FString::Join(Format.EngineVersions, TEXT(", ")));
				}
				else if (Format.IsUnrealEngine())
				{
					OutReason = FString::Printf(
						TEXT("Every Unreal Engine build is for an engine newer than this editor's UE_%d.%d, and none would load here."),
						RunningEngine.Major,
						RunningEngine.Minor);
				}
				else if (OutReason.IsEmpty())
				{
					// Without a reason of its own, a listing whose only installable format is MetaHuman
					// would be reported as having none of the formats this installs, which is untrue.
					OutReason = FString::Printf(
						TEXT("Every %ls build is for an engine newer than this editor's UE_%d.%d, and none would load here."),
						Format.Code == TEXT("metahuman") ? TEXT("MetaHuman") : *Format.Code,
						RunningEngine.Major,
						RunningEngine.Minor);
				}

				continue;
			}
		}

		// Compiled code loads only in the engine it was built for, unlike content, which loads in newer ones.
		if (GetInstallKind(Option.DistributionMethod) == EFabInstallKind::Plugin
			&& RunningEngine.IsNewerThan(FFabEngineVersion::Parse(Option.EngineVersion)))
		{
			OutReason = FString::Printf(
				TEXT("Its code plugin has no build for this editor's UE_%d.%d, and a build for an older engine would not load."),
				RunningEngine.Major,
				RunningEngine.Minor);
			continue;
		}

		Options.Add(MoveTemp(Option));
	}

	// Decided on the options rather than the formats, so the others go only once gltf is offered.
	if (bIsQuixel && Options.ContainsByPredicate([](const FInstallOption& Option) { return Option.AssetFormat == TEXT("gltf"); }))
	{
		Options.RemoveAll([](const FInstallOption& Option)
		{
			return Option.AssetFormat == TEXT("fbx") || Option.AssetFormat == TEXT("glb") || Option.AssetFormat == TEXT("converted-files");
		});
	}

	// Fab's order puts fbx before gltf, and the agent installs the first option when the user names no format.
	const TArray<FString>& Preference = GetInstallableFormats();
	Options.StableSort([&Preference](const FInstallOption& A, const FInstallOption& B)
	{
		return Preference.IndexOfByKey(A.AssetFormat) < Preference.IndexOfByKey(B.AssetFormat);
	});

	return Options;
}

FabToolsetJson::FInstallability FabToolsetJson::GetInstallability(const FFabOwnedListing& Owned, const FFabEngineVersion& RunningEngine)
{
	FInstallability Result;

	if (!Owned.bCanRequestDownloadUrl)
	{
		// Also what Fab reports for a while after the item is added to the library.
		Result.Reason = TEXT("Fab does not offer a download for this entitlement. If it was added to the library moments ago, "
							 "Fab may still be syncing it: try again shortly.");
		return Result;
	}

	FString FormatReason;
	Result.Options = GetInstallOptions(Owned.AssetFormats, Owned.bIsQuixel, RunningEngine, FormatReason);
	if (Result.IsInstallable())
	{
		return Result;
	}

	// Most specific first. A listing that is no longer live reports no formats at all, which would
	// otherwise read as an asset in formats nobody can use.
	if (!Owned.bIsActiveInLive && Owned.AssetFormats.IsEmpty())
	{
		Result.Reason = TEXT("The listing is no longer live on Fab, and Fab reports no formats for it.");
	}
	else if (!FormatReason.IsEmpty())
	{
		Result.Reason = FormatReason;
	}
	else
	{
		Result.Reason = TEXT("It has none of the formats install_fab_listing installs: unreal-engine, glb, gltf, fbx, "
			"converted-files or metahuman.");
	}

	return Result;
}

bool FabToolsetJson::ResolveGltfArchiveRoute(
	bool bDetailOk,
	const FFabListingDetail& Detail,
	const FString& DetailError,
	const TOptional<bool>& KnownQuixel,
	bool& bOutIsQuixel,
	FString& OutError)
{
	bOutIsQuixel = false;
	OutError.Reset();

	if (bDetailOk)
	{
		// Detail is Fab's newest word, but only where it names the seller. One that does not says
		// nothing either way, and must not stand for "not Megascans".
		if (Detail.bHasSellerIdentity)
		{
			bOutIsQuixel = Detail.bIsQuixel;
			return true;
		}

		if (KnownQuixel.IsSet())
		{
			bOutIsQuixel = KnownQuixel.GetValue();
			return true;
		}

		OutError = TEXT(
			"Nothing was installed. Fab's listing details for this listing do not name its seller, and no earlier "
			"search_fab_my_library or search_fab_listings result in this session did either, so it is not known "
			"whether it is Quixel Megascans content, which decides how a gltf archive is imported. Find it with "
			"search_fab_my_library and try again, try another of the listing's installOptions, or install it from "
			"the Fab tab.");
		return false;
	}

	switch (Detail.Failure)
	{
	case EFabCatalogFailure::NotFound:
		// fallthrough
	case EFabCatalogFailure::MatureContentHidden:
		// Detail will not show this listing to this account, which says nothing against its owner
		// downloading it - nor which import it needs. Only an earlier answer from Fab can say that.
		if (KnownQuixel.IsSet())
		{
			bOutIsQuixel = KnownQuixel.GetValue();
			return true;
		}

		OutError = TEXT(
			"Nothing was installed. Fab's listing details do not show this listing to this account, and no earlier "
			"search_fab_my_library or search_fab_listings result in this session said whether it is Quixel Megascans "
			"content, which decides how a gltf archive is imported. Find it with search_fab_my_library and try again, "
			"try another of the listing's installOptions, or install it from the Fab tab.");
		return false;

	case EFabCatalogFailure::EndpointDisabled:
		OutError = TEXT(
			"Nothing was installed. Fab has switched off listing details, which install_fab_listing reads to tell "
			"whether a gltf archive is Quixel Megascans content, and so how to import it. That stays switched off "
			"for now, so do not retry this option, and get_fab_listing_details is unavailable too. Tell the user; "
			"another of the listing's installOptions may still install, or they can install it from the Fab tab.");
		return false;

	default:
		OutError = DetailError.IsEmpty()
			? FString(TEXT("Nothing was installed: Fab could not be asked whether this gltf archive is Quixel Megascans "
				"content, which decides how it is imported. Try again shortly."))
			: FString::Printf(
				TEXT("Nothing was installed: Fab could not be asked whether this gltf archive is Quixel Megascans "
					 "content, which decides how it is imported. The lookup failed: %ls"),
				*DetailError);
		return false;
	}
}

FString FabToolsetJson::SerializeInstallStarted(
	const FString& ListingId,
	const FString& AssetFormat,
	const FString& EngineVersion,
	const FString& Title,
	EFabInstallKind Kind)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("listingId"), ListingId);
	Root->SetStringField(TEXT("assetFormat"), AssetFormat);
	if (!EngineVersion.IsEmpty())
	{
		Root->SetStringField(TEXT("engineVersion"), EngineVersion);
	}
	Root->SetStringField(TEXT("title"), Title);

	// Never "installed": the workflow reports nothing back once the download is handed over, so
	// claiming completion here would be a guess the caller would relay as fact.
	Root->SetStringField(TEXT("status"), TEXT("handed-to-editor"));

	const bool bIsPlugin = Kind == EFabInstallKind::Plugin;
	Root->SetStringField(TEXT("kind"), bIsPlugin ? TEXT("plugin") : TEXT("content"));

	// Two different unfinished states, and the difference is the user's to act on. Content finishes
	// on its own; a plugin stops and waits for a restart that only the user can agree to. A caller
	// told only "the download has started" would leave them waiting for something that never
	// arrives.
	Root->SetStringField(TEXT("message"), bIsPlugin
		? TEXT("The plugin download has started. When it finishes the editor asks to restart, and the "
			   "plugin does nothing until the user accepts. Tell them to expect that prompt. Progress "
			   "appears in the editor; the plugin is not usable yet.")
		: TEXT("The download has started. Import progress appears in the editor; the asset is not ready yet."));

	return SerializeObject(Root);
}

FString FabToolsetJson::SerializeInstallAlreadyRunning(const FString& ListingId, const FString& AssetFormat, const FString& Title)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("listingId"), ListingId);
	Root->SetStringField(TEXT("assetFormat"), AssetFormat);
	Root->SetStringField(TEXT("title"), Title);

	Root->SetStringField(TEXT("status"), TEXT("already-in-progress"));
	Root->SetStringField(TEXT("message"),
		TEXT("This asset is already downloading, started either by an earlier call or in the Fab tab. "
			 "Nothing new was started. Progress appears in the editor; do not install it again."));

	return SerializeObject(Root);
}

bool FabToolsetJson::HasDistinctFileIds(const TArray<FFabResolvedDownload>& Files)
{
	// FString hashes and compares without case, which is how install_fab_listing matches the
	// fileId it is given, so two ids this treats as distinct are ones that call can tell apart.
	TSet<FString> FileIds;
	for (const FFabResolvedDownload& File : Files)
	{
		bool bAlreadyInSet = false;
		FileIds.Add(File.ArtifactId, &bAlreadyInSet);

		// IsSafeIdentifier rejects an empty id too, and install_fab_listing refuses a fileId it rejects.
		if (!IsSafeIdentifier(File.ArtifactId) || bAlreadyInSet)
		{
			return false;
		}
	}

	return true;
}

FString FabToolsetJson::SerializeChooseFile(
	const FString& ListingId,
	const FString& AssetFormat,
	const FString& Title,
	const TArray<FFabResolvedDownload>& Files)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("listingId"), ListingId);
	Root->SetStringField(TEXT("assetFormat"), AssetFormat);
	Root->SetStringField(TEXT("title"), Title);
	Root->SetStringField(TEXT("status"), TEXT("choose-file"));

	TArray<TSharedPtr<FJsonValue>> FileValues;
	FileValues.Reserve(Files.Num());
	for (const FFabResolvedDownload& File : Files)
	{
		const TSharedRef<FJsonObject> FileJson = MakeShared<FJsonObject>();
		FileJson->SetStringField(TEXT("fileId"), File.ArtifactId);
		FileJson->SetStringField(TEXT("fileName"), File.FileName);
		FileValues.Add(MakeShared<FJsonValueObject>(FileJson));
	}
	Root->SetArrayField(TEXT("files"), FileValues);

	Root->SetStringField(TEXT("message"),
		TEXT("Fab has several files for this format and nothing was downloaded. Ask the user which one they "
			 "want - the names usually say what differs - then call install_fab_listing again with the same "
			 "arguments and that file's fileId."));

	return SerializeObject(Root);
}

FString FabToolsetJson::SerializeSignInStarted()
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("status"), TEXT("browser-opened"));
	Root->SetStringField(TEXT("message"),
		TEXT("A browser window has been opened for Epic sign-in. The user must complete it there. "
			 "Sign-in cannot be confirmed from here - call search_fab_my_library afterwards to check."));

	return SerializeObject(Root);
}

FString FabToolsetJson::SerializeCatalogPage(const FString& Query, const FFabCatalogPage& Page, const FFabEngineVersion& RunningEngine)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("query"), Query);

	TArray<TSharedPtr<FJsonValue>> Results;
	Results.Reserve(Page.Listings.Num());
	for (const FFabCatalogListing& Listing : Page.Listings)
	{
		Results.Add(MakeShared<FJsonValueObject>(CatalogListingToJson(Listing, RunningEngine)));
	}
	Root->SetArrayField(TEXT("results"), Results);

	// Emitted only when there is one, so its absence is the end of the results rather than a field
	// the caller has to compare against an empty string.
	if (Page.HasMore())
	{
		Root->SetStringField(TEXT("nextCursor"), Page.NextCursor);
	}

	return SerializeObject(Root);
}

FString FabToolsetJson::SerializeListingDetail(const FFabListingDetail& Detail)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();

	Root->SetStringField(TEXT("listingId"), Detail.Uid);
	Root->SetStringField(TEXT("title"), Detail.Title);
	Root->SetStringField(TEXT("seller"), Detail.SellerName);
	Root->SetStringField(TEXT("listingType"), Detail.ListingType);

	if (!Detail.CategoryName.IsEmpty())
	{
		Root->SetStringField(TEXT("category"), Detail.CategoryName);
	}

	bool bDescriptionTruncated = false;
	Root->SetStringField(TEXT("description"), TruncateDescription(Detail.Description, bDescriptionTruncated));
	if (bDescriptionTruncated)
	{
		// Stated rather than left for the caller to infer from a sentence that stops mid-word. A
		// caller that knows the text was cut can say so instead of summarising a partial paragraph
		// as though it were the whole description.
		Root->SetBoolField(TEXT("descriptionTruncated"), true);
	}

	AddStringArray(Root, TEXT("tags"), Detail.Tags);
	AddListingLicenses(Root, Detail.Licenses);

	// The codes as before, from the field older callers fill. The Unreal format's specs come from the
	// whole formats, and only where the route reported them.
	AddStringArray(Root, TEXT("assetFormats"), Detail.AssetFormatCodes);
	AddUnrealFormatSpecs(Root, Detail.AssetFormats);

	Root->SetBoolField(TEXT("free"), Detail.bIsFree);

	// Stated because it changes how the listing installs, which nothing else in the result says:
	// free stays false, and the license's price is the undiscounted one.
	if (Detail.bIsLimitedTimeFree)
	{
		Root->SetBoolField(TEXT("limitedTimeFree"), true);
		if (!Detail.LimitedTimeFreeUntil.IsEmpty())
		{
			Root->SetStringField(TEXT("freeUntil"), Detail.LimitedTimeFreeUntil);
		}
	}

	AddRating(Root, Detail.AverageRating, Detail.RatingCount);

	if (!Detail.PublishedAt.IsEmpty())
	{
		Root->SetStringField(TEXT("publishedAt"), Detail.PublishedAt);
	}

	if (!Detail.FabUrl.IsEmpty())
	{
		Root->SetStringField(TEXT("fabUrl"), Detail.FabUrl);
	}

	if (Detail.bIsMature)
	{
		Root->SetBoolField(TEXT("mature"), true);
	}

	// Only these two of the several AI flags Fab carries: they bear on what the user may do with the
	// asset; the rest are catalog bookkeeping. Sent even when false, as Fab sends them.
	Root->SetBoolField(TEXT("aiTrainingForbidden"), Detail.bIsAiForbidden);
	Root->SetBoolField(TEXT("aiGenerated"), Detail.bIsAiGenerated);

	return SerializeObject(Root);
}

FString FabToolsetJson::SerializeOwnedListingPage(const FString& Query, const FFabOwnedListingPage& Page, const FFabEngineVersion& RunningEngine)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("query"), Query);

	TArray<TSharedPtr<FJsonValue>> Results;
	Results.Reserve(Page.Listings.Num());
	for (const FFabOwnedListing& Owned : Page.Listings)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();

		Json->SetStringField(TEXT("listingId"), Owned.ListingUid);
		Json->SetStringField(TEXT("title"), Owned.Title);
		Json->SetStringField(TEXT("seller"), Owned.SellerName);
		Json->SetStringField(TEXT("listingType"), Owned.ListingType);

		// Left out rather than empty when there is none, as in a search result, so that no link is offered.
		if (!Owned.FabUrl.IsEmpty())
		{
			Json->SetStringField(TEXT("fabUrl"), Owned.FabUrl);
		}

		// What the seller and license filters take, which the name and display text are not.
		if (!Owned.SellerId.IsEmpty())
		{
			Json->SetStringField(TEXT("sellerId"), Owned.SellerId);
		}
		AddStringArray(Json, TEXT("licenses"), Owned.LicenseSlugs);

		if (!Owned.Source.IsEmpty())
		{
			Json->SetStringField(TEXT("acquiredVia"), Owned.Source);
		}

		if (!Owned.CreatedAt.IsEmpty())
		{
			Json->SetStringField(TEXT("addedAt"), Owned.CreatedAt);
		}

		AddAssetFormats(Json, Owned.AssetFormats);
		AddThumbnail(Json, Owned.Thumbnails);

		// Ownership is the whole point of this route, so it is stated rather than implied.
		Json->SetBoolField(TEXT("owned"), true);

		// The options and the reason are each emitted only in their own case, so that neither is
		// present empty for a caller to pass on or to read as a warning.
		const FInstallability Installability = GetInstallability(Owned, RunningEngine);
		Json->SetBoolField(TEXT("installable"), Installability.IsInstallable());
		if (Installability.IsInstallable())
		{
			Json->SetArrayField(TEXT("installOptions"), InstallOptionsToJson(Installability.Options));
		}
		else
		{
			Json->SetStringField(TEXT("notInstallableReason"), Installability.Reason);
		}

		Results.Add(MakeShared<FJsonValueObject>(Json));
	}
	Root->SetArrayField(TEXT("results"), Results);

	if (Page.HasMore())
	{
		Root->SetStringField(TEXT("nextCursor"), Page.NextCursor);
	}

	return SerializeObject(Root);
}

FString FabToolsetJson::SerializeSellerPage(const FString& Query, const FFabSellerPage& Page)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("query"), Query);

	TArray<TSharedPtr<FJsonValue>> Results;
	Results.Reserve(Page.Sellers.Num());
	for (const FFabSeller& Seller : Page.Sellers)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("sellerId"), Seller.SellerId);
		Json->SetStringField(TEXT("sellerName"), Seller.SellerName);

		// Omitted when Fab gives none, as fabUrl is, so that the agent gives no link rather than an empty one.
		if (!Seller.TraderStatus.IsEmpty())
		{
			Json->SetStringField(TEXT("traderStatus"), Seller.TraderStatus);
		}

		if (!Seller.ProfileUrl.IsEmpty())
		{
			Json->SetStringField(TEXT("profileUrl"), Seller.ProfileUrl);
		}

		Results.Add(MakeShared<FJsonValueObject>(Json));
	}
	Root->SetArrayField(TEXT("results"), Results);

	if (Page.HasMore())
	{
		Root->SetStringField(TEXT("nextCursor"), Page.NextCursor);
	}

	return SerializeObject(Root);
}
