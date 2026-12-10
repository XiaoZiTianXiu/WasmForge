// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FabToolset.h"
#include "FabToolsetJson.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const auto FabToolsetTestFlags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;

	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Root);
		return Root;
	}

	FFabEngineVersion MakeEngine(int32 Major, int32 Minor)
	{
		FFabEngineVersion Engine;
		Engine.Major = Major;
		Engine.Minor = Minor;
		return Engine;
	}

	/** An asset pack with builds for 5.5 and 5.6, owned and downloadable. */
	FFabOwnedListing MakeInstallableOwned()
	{
		FFabCatalogAssetFormat UnrealFormat;
		UnrealFormat.Code = TEXT("unreal-engine");
		UnrealFormat.EngineVersions = {TEXT("UE_5.5"), TEXT("UE_5.6")};
		UnrealFormat.DistributionMethod = TEXT("asset_pack");

		FFabOwnedListing Owned;
		Owned.ListingUid = TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125");
		Owned.Title = TEXT("Norway Maple");
		Owned.SellerName = TEXT("Quixel Megascans");
		Owned.bCanRequestDownloadUrl = true;
		Owned.AssetFormats.Add(UnrealFormat);

		return Owned;
	}

	/** The same asset with its Unreal format's distribution method replaced. */
	FFabOwnedListing MakeOwnedWithDistributionMethod(const FString& DistributionMethod)
	{
		FFabOwnedListing Owned = MakeInstallableOwned();
		Owned.AssetFormats[0].DistributionMethod = DistributionMethod;
		return Owned;
	}

	/** A Unity-only asset: owned, listable, and nothing install_fab_listing can fetch. */
	FFabOwnedListing MakeUnityOnlyOwned()
	{
		FFabCatalogAssetFormat UnityFormat;
		UnityFormat.Code = TEXT("unity");

		FFabOwnedListing Owned;
		Owned.ListingUid = TEXT("77ee88ff-9900-4122-8334-455667788990");
		Owned.Title = TEXT("Unity Only Shader Set");
		Owned.bCanRequestDownloadUrl = true;
		Owned.AssetFormats.Add(UnityFormat);

		return Owned;
	}
}

BEGIN_DEFINE_SPEC(FFabToolsetJsonSpec, "FabToolset.Json", FabToolsetTestFlags)
	/** The first result of a serialized page, or null with the test already failed. */
	TSharedPtr<FJsonObject> FirstResultOf(const FString& Serialized);
END_DEFINE_SPEC(FFabToolsetJsonSpec)

TSharedPtr<FJsonObject> FFabToolsetJsonSpec::FirstResultOf(const FString& Serialized)
{
	const TSharedPtr<FJsonObject> Root = ParseObject(Serialized);
	if (!Root)
	{
		AddError(TEXT("The serialized page was not readable JSON."));
		return nullptr;
	}

	const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
	if (!Root->TryGetArrayField(TEXT("results"), Results) || Results->IsEmpty())
	{
		AddError(TEXT("The serialized page carried no results."));
		return nullptr;
	}

	const TSharedPtr<FJsonObject>* First = nullptr;
	if (!(*Results)[0]->TryGetObject(First))
	{
		AddError(TEXT("The first result was not an object."));
		return nullptr;
	}

	return *First;
}

void FFabToolsetJsonSpec::Define()
{
	Describe("Identifier validation", [this]()
	{
		It("accepts the identifiers Fab issues", [this]()
		{
			// A listing uid, a hex item id, and an engine version with a dot.
			TestTrue(TEXT("listing id"), FabToolsetJson::IsSafeIdentifier(TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125")));
			TestTrue(TEXT("item id"), FabToolsetJson::IsSafeIdentifier(TEXT("fd7dd72feb27420a84e96757bb6b1d2d")));
			TestTrue(TEXT("dotted engine version"), FabToolsetJson::IsSafeIdentifier(TEXT("UE_5.7")));
		});

		It("rejects an empty identifier", [this]()
		{
			TestFalse(TEXT("empty"), FabToolsetJson::IsSafeIdentifier(FString()));
		});

		It("rejects path separators", [this]()
		{
			// The listing id becomes the installed asset's id, which the install workflows turn
			// into a directory.
			TestFalse(TEXT("forward slash"), FabToolsetJson::IsSafeIdentifier(TEXT("assets/evil")));
			TestFalse(TEXT("backslash"), FabToolsetJson::IsSafeIdentifier(TEXT("assets\\evil")));
			TestFalse(TEXT("drive letter"), FabToolsetJson::IsSafeIdentifier(TEXT("C:temp")));
		});

		It("rejects a parent directory reference", [this]()
		{
			TestFalse(TEXT("bare"), FabToolsetJson::IsSafeIdentifier(TEXT("..")));
			TestFalse(TEXT("embedded"), FabToolsetJson::IsSafeIdentifier(TEXT("a..b")));
		});

		It("rejects an id that starts or ends with a dot", [this]()
		{
			// "." names the current directory, so an asset id of "." would make the download cache
			// itself the install directory, and a url would drop it from the path.
			TestFalse(TEXT("lone dot"), FabToolsetJson::IsSafeIdentifier(TEXT(".")));
			TestFalse(TEXT("leading dot"), FabToolsetJson::IsSafeIdentifier(TEXT(".x")));
			TestFalse(TEXT("trailing dot"), FabToolsetJson::IsSafeIdentifier(TEXT("x.")));
		});

		It("rejects characters that would change a url", [this]()
		{
			// The listing id is a path segment of the download-info request.
			TestFalse(TEXT("query"), FabToolsetJson::IsSafeIdentifier(TEXT("id?count=1")));
			TestFalse(TEXT("fragment"), FabToolsetJson::IsSafeIdentifier(TEXT("id#frag")));
			TestFalse(TEXT("percent"), FabToolsetJson::IsSafeIdentifier(TEXT("id%2Fevil")));
			TestFalse(TEXT("space"), FabToolsetJson::IsSafeIdentifier(TEXT("two words")));
		});

		It("rejects letters from other scripts", [this]()
		{
			// U+0430 reads as "a" and is not one. The allowlist is written as ASCII ranges rather
			// than handed to a character classifier for exactly this reason. Built from the code
			// point so the source file stays ASCII and the check does not depend on how a
			// compiler reads this file's encoding.
			const FString CyrillicA = FString::Chr(static_cast<TCHAR>(0x0430)) + TEXT("sset");
			TestFalse(TEXT("cyrillic a"), FabToolsetJson::IsSafeIdentifier(CyrillicA));
		});
	});

	Describe("Date validation", [this]()
	{
		It("accepts a calendar day written YYYY-MM-DD", [this]()
		{
			TestTrue(TEXT("plain"), FabToolsetJson::IsIsoDate(TEXT("2026-01-15")));
			TestTrue(TEXT("leap day"), FabToolsetJson::IsIsoDate(TEXT("2024-02-29")));
		});

		It("rejects other layouts, which the route would read its own way", [this]()
		{
			TestFalse(TEXT("empty"), FabToolsetJson::IsIsoDate(FString()));
			TestFalse(TEXT("slashes"), FabToolsetJson::IsIsoDate(TEXT("2026/01/15")));
			TestFalse(TEXT("day first"), FabToolsetJson::IsIsoDate(TEXT("15-01-2026")));
			TestFalse(TEXT("unpadded"), FabToolsetJson::IsIsoDate(TEXT("2026-1-15")));
			TestFalse(TEXT("with time"), FabToolsetJson::IsIsoDate(TEXT("2026-01-15T00:00:00")));
			TestFalse(TEXT("words"), FabToolsetJson::IsIsoDate(TEXT("last month")));
			TestFalse(TEXT("signed month"), FabToolsetJson::IsIsoDate(TEXT("2026-+1-15")));
			TestFalse(TEXT("space-padded month"), FabToolsetJson::IsIsoDate(TEXT("2026- 1-15")));
		});

		It("rejects a day the calendar does not have", [this]()
		{
			TestFalse(TEXT("month 13"), FabToolsetJson::IsIsoDate(TEXT("2026-13-01")));
			TestFalse(TEXT("not a leap year"), FabToolsetJson::IsIsoDate(TEXT("2026-02-29")));
		});
	});

	Describe("Display title", [this]()
	{
		It("keeps a title as the user would read it", [this]()
		{
			// Spaces, punctuation and non-ASCII letters all pass: this is the name of something
			// somebody bought, not an identifier.
			TestEqual(TEXT("spaces and punctuation"),
				FabToolsetJson::SanitizeDisplayTitle(TEXT("Dark Ruins - Vol. 2"), TEXT("fallback")),
				TEXT("Dark Ruins - Vol. 2"));

			const FString Accented = FString::Chr(static_cast<TCHAR>(0x00E9)) + TEXT("cole");
			TestEqual(TEXT("non-ascii letter"),
				FabToolsetJson::SanitizeDisplayTitle(Accented, TEXT("fallback")), Accented);
		});

		It("falls back when nothing usable was supplied", [this]()
		{
			// The default for the parameter, and the two ways a supplied title can still amount to
			// nothing.
			TestEqual(TEXT("empty"),
				FabToolsetJson::SanitizeDisplayTitle(FString(), TEXT("abc123")), TEXT("abc123"));
			TestEqual(TEXT("whitespace"),
				FabToolsetJson::SanitizeDisplayTitle(TEXT("   "), TEXT("abc123")), TEXT("abc123"));
			TestEqual(TEXT("control characters only"),
				FabToolsetJson::SanitizeDisplayTitle(TEXT("\n\t"), TEXT("abc123")), TEXT("abc123"));
		});

		It("collapses a title broken across lines onto one line", [this]()
		{
			// The notification is a single line, so a newline in it renders as a box or ends the
			// line early.
			TestEqual(TEXT("newline becomes a space"),
				FabToolsetJson::SanitizeDisplayTitle(TEXT("Norway\nMaple"), TEXT("fallback")),
				TEXT("Norway Maple"));
			TestEqual(TEXT("run collapses"),
				FabToolsetJson::SanitizeDisplayTitle(TEXT("Norway \n\t Maple"), TEXT("fallback")),
				TEXT("Norway Maple"));

			// The Unicode line breaks end a line just as a newline does.
			for (const TCHAR LineBreak : {static_cast<TCHAR>(0x0085), static_cast<TCHAR>(0x2028), static_cast<TCHAR>(0x2029)})
			{
				TestEqual(FString::Printf(TEXT("U+%04X becomes a space"), static_cast<uint32>(LineBreak)),
					FabToolsetJson::SanitizeDisplayTitle(TEXT("Norway") + FString::Chr(LineBreak) + TEXT("Maple"), TEXT("fallback")),
					TEXT("Norway Maple"));
			}
		});

		It("bounds the length", [this]()
		{
			// Whatever this returns is echoed in the result as the name of the download, so it has
			// to be the part that fits rather than everything the caller sent.
			const FString TooLong = FString::ChrN(400, TEXT('a'));
			const FString Clamped = FabToolsetJson::SanitizeDisplayTitle(TooLong, TEXT("fallback"));

			TestTrue(TEXT("shortened"), Clamped.Len() < TooLong.Len());
			TestFalse(TEXT("not the fallback"), Clamped.Equals(TEXT("fallback")));
		});

		It("keeps a surrogate pair whole at the length limit", [this]()
		{
			// The first half of a pair alone is not a character, and would reach the notification as a
			// box. The limit is read back from the function rather than repeated here.
			const int32 Limit = FabToolsetJson::SanitizeDisplayTitle(FString::ChrN(400, TEXT('a')), TEXT("fallback")).Len();

			FString Pair;
			Pair.AppendChar(static_cast<TCHAR>(0xD83D));
			Pair.AppendChar(static_cast<TCHAR>(0xDE00));

			TestEqual(TEXT("pair dropped when only half fits"),
				FabToolsetJson::SanitizeDisplayTitle(FString::ChrN(Limit - 1, TEXT('a')) + Pair, TEXT("fallback")),
				FString::ChrN(Limit - 1, TEXT('a')));
			TestEqual(TEXT("pair kept when it fits"),
				FabToolsetJson::SanitizeDisplayTitle(FString::ChrN(Limit - 2, TEXT('a')) + Pair, TEXT("fallback")),
				FString::ChrN(Limit - 2, TEXT('a')) + Pair);
		});
	});

	Describe("Install argument validation", [this]()
	{
		// These run ahead of the module lookup, and none starts a request. No test here passes a
		// complete set of valid arguments, because that one would.
		auto ErrorFor = [](
			const FString& ListingId,
			const FString& AssetFormat,
			const FString& EngineVersion = FString(),
			const FString& DistributionMethod = FString(),
			const FString& FileId = FString())
		{
			const TStrongObjectPtr<UAsyncFunctionResultString> Result(
				UFabToolset::InstallFabListing(ListingId, AssetFormat, EngineVersion, DistributionMethod, FString(), FileId));

			return Result.IsValid() ? Result->Error : FString();
		};

		const FString ListingId = TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125");

		// The running engine's own version, which is never newer than itself. A fixed one would trip
		// the newer-engine check first on an older editor, and the check a test aims at would never
		// be reached.
		const FFabEngineVersion RunningEngine = FFabEngineVersion::Running();
		const FString RunningVersion = FString::Printf(TEXT("UE_%d.%d"), RunningEngine.Major, RunningEngine.Minor);

		It("rejects a missing listing id and says where to get one", [this, ErrorFor, RunningVersion]()
		{
			// Matched against the message rather than merely against emptiness: the module lookup
			// also answers with an error, and these checks are only worth anything if they still run
			// ahead of that one.
			const FString Error = ErrorFor(FString(), TEXT("unreal-engine"), RunningVersion, TEXT("asset_pack"));
			TestTrue(TEXT("names the argument"), Error.Contains(TEXT("listingId is required")));
			TestTrue(TEXT("names the tool to call"), Error.Contains(TEXT("search_fab_my_library")));
			TestTrue(TEXT("names the route for free listings"), Error.Contains(TEXT("search_fab_listings")));
		});

		It("rejects a listing id that was not copied unchanged", [this, ErrorFor]()
		{
			TestTrue(TEXT("path"), ErrorFor(TEXT("../../etc"), TEXT("glb")).Contains(TEXT("copied unchanged")));
			TestTrue(TEXT("query"), ErrorFor(TEXT("id?x=1"), TEXT("glb")).Contains(TEXT("copied unchanged")));
		});

		It("rejects a format this editor does not install", [this, ErrorFor, ListingId]()
		{
			TestTrue(TEXT("missing"), ErrorFor(ListingId, FString()).Contains(TEXT("assetFormat must be")));
			TestTrue(TEXT("unity"), ErrorFor(ListingId, TEXT("unity")).Contains(TEXT("assetFormat must be")));
			TestTrue(TEXT("usd"), ErrorFor(ListingId, TEXT("usd")).Contains(TEXT("assetFormat must be")));
		});

		It("takes the format exactly as returned", [this, ErrorFor, ListingId]()
		{
			// Results spell it in lower case, and the caller is told to pass it unchanged.
			TestTrue(TEXT("upper case"), ErrorFor(ListingId, TEXT("GLB")).Contains(TEXT("assetFormat must be")));
		});

		It("requires an engine version for the Unreal format", [this, ErrorFor, ListingId]()
		{
			// The Unreal format builds per engine version, so there is nothing to resolve without
			// one - and the remedy has to name where it comes from.
			const FString Error = ErrorFor(ListingId, TEXT("unreal-engine"), FString(), TEXT("asset_pack"));
			TestTrue(TEXT("names the argument"), Error.Contains(TEXT("engineVersion is required")));
			TestTrue(TEXT("names the tool to call"), Error.Contains(TEXT("search_fab_my_library")));
		});

		It("rejects an engine version in another spelling", [this, ErrorFor, ListingId]()
		{
			TestTrue(TEXT("no prefix"),
				ErrorFor(ListingId, TEXT("unreal-engine"), TEXT("5.6"), TEXT("asset_pack")).Contains(TEXT("copied unchanged")));
			TestTrue(TEXT("metahuman too"),
				ErrorFor(ListingId, TEXT("metahuman"), TEXT("latest")).Contains(TEXT("copied unchanged")));
		});

		It("rejects a build for a newer engine than the one running", [this, ErrorFor, ListingId]()
		{
			// Picked out of engineVersions by hand rather than copied from an option. Content built
			// for a newer engine would download and then fail to load.
			TestTrue(TEXT("names the reason"),
				ErrorFor(ListingId, TEXT("unreal-engine"), TEXT("UE_99.0"), TEXT("asset_pack")).Contains(TEXT("newer than this editor")));
		});

		It("rejects a missing distribution method for the Unreal format rather than guessing one", [this, ErrorFor, ListingId, RunningVersion]()
		{
			// The check that matters most here. A default would install a code plugin as content:
			// source and binaries unpacked under the project's Content directory, nothing mounted,
			// and a result claiming the install started.
			const FString Error = ErrorFor(ListingId, TEXT("unreal-engine"), RunningVersion, FString());
			TestTrue(TEXT("names the accepted values"), Error.Contains(TEXT("code_plugin")));
			TestTrue(TEXT("names the tool to call"), Error.Contains(TEXT("search_fab_my_library")));
		});

		It("rejects a distribution method this editor cannot install", [this, ErrorFor, ListingId, RunningVersion]()
		{
			// Matched on the message, as above: any error at all would also pass for the missing-plugin
			// one an editor built with Fab but running without it returns.
			TestTrue(TEXT("engine"),
				ErrorFor(ListingId, TEXT("unreal-engine"), RunningVersion, TEXT("engine")).Contains(TEXT("distributionMethod must be")));
			TestTrue(TEXT("invented"),
				ErrorFor(ListingId, TEXT("unreal-engine"), RunningVersion, TEXT("plugin")).Contains(TEXT("distributionMethod must be")));
		});

		It("rejects a file id that was not copied unchanged", [this, ErrorFor, ListingId]()
		{
			TestTrue(TEXT("names the argument"),
				ErrorFor(ListingId, TEXT("glb"), FString(), FString(), TEXT("../x")).Contains(TEXT("fileId must be")));
		});

		It("rejects a file id for the Unreal format, which never offers a choice", [this, ErrorFor, ListingId, RunningVersion]()
		{
			// The id is well formed, so only the format makes it wrong. Ignoring it would report a
			// started install of something other than the file the user picked.
			TestTrue(TEXT("names the argument"),
				ErrorFor(ListingId, TEXT("unreal-engine"), RunningVersion, TEXT("asset_pack"), TEXT("3b1f0c9e2a8d4f6b9c7e1a2b3c4d5e6f"))
					.Contains(TEXT("fileId does not apply to unreal-engine")));
		});
	});

	Describe("Format filter", [this]()
	{
		It("names no format when the caller names none, so that each tool applies its own default", [this]()
		{
			// search_fab_listings then asks for the installable formats, and search_fab_my_library for every
			// format the user owns.
			TArray<FString> Formats = {TEXT("stale")};
			TestTrue(TEXT("accepted"), FabToolsetJson::ResolveAssetFormatFilter(FString(), Formats));
			TestTrue(TEXT("no format"), Formats.IsEmpty());

			Formats = {TEXT("stale")};
			TestTrue(TEXT("only separators"), FabToolsetJson::ResolveAssetFormatFilter(TEXT(" , ,"), Formats));
			TestTrue(TEXT("no format again"), Formats.IsEmpty());
		});

		It("accepts every format the website library's Formats filter offers", [this]()
		{
			const TCHAR* const WebsiteFormats[] =
			{
				TEXT("uefn"), TEXT("uefn-source"), TEXT("unreal-engine"), TEXT("unity"), TEXT("metahuman"), TEXT("fbx"),
				TEXT("glb"), TEXT("gltf"), TEXT("obj"), TEXT("usd"), TEXT("usdz"), TEXT("3ds-max"), TEXT("blender"),
				TEXT("cinema-4d"), TEXT("maya"), TEXT("z-brush"), TEXT("texture-set"), TEXT("converted-files"),
				TEXT("additional-files"),
			};

			for (const TCHAR* Format : WebsiteFormats)
			{
				TArray<FString> Formats;
				TestTrue(Format, FabToolsetJson::ResolveAssetFormatFilter(Format, Formats) && Formats.Contains(Format));
			}
		});

		It("advertises the installable formats as search_fab_listings' AssetFormats default", [this]()
		{
			const UFunction* const Function = UFabToolset::StaticClass()->FindFunctionByName(
				GET_FUNCTION_NAME_CHECKED(UFabToolset, SearchFabListings));
			if (!TestNotNull(TEXT("SearchFabListings"), Function))
			{
				return;
			}

			TestEqual(TEXT("default"), Function->GetMetaData(TEXT("CPP_Default_AssetFormats")),
				FString::Join(FabToolsetJson::GetInstallableFormats(), TEXT(",")));
		});

		It("takes several formats, and adds converted-files once for glb and gltf", [this]()
		{
			TArray<FString> Formats;
			TestTrue(TEXT("accepted"), FabToolsetJson::ResolveAssetFormatFilter(TEXT("glb, FBX ,gltf,glb"), Formats));
			TestEqual(TEXT("formats"), Formats, TArray<FString>{TEXT("glb"), TEXT("converted-files"), TEXT("fbx"), TEXT("gltf")});
		});

		It("rejects the whole filter when one format is unknown", [this]()
		{
			// Fab ignores a code it does not know, so passing the rest would widen the search unseen.
			TArray<FString> Formats;
			TestFalse(TEXT("rejected"), FabToolsetJson::ResolveAssetFormatFilter(TEXT("unity,blend"), Formats));
			TestTrue(TEXT("nothing to search"), Formats.IsEmpty());
		});
	});

	Describe("Rating filter", [this]()
	{
		const auto FindSearchFunction = [this]() -> const UFunction*
		{
			const UFunction* const Function = UFabToolset::StaticClass()->FindFunctionByName(
				GET_FUNCTION_NAME_CHECKED(UFabToolset, SearchFabListings));
			TestNotNull(TEXT("SearchFabListings"), Function);
			return Function;
		};

		It("advertises a whole-number MinAverageRating from 0 to 5, defaulting to no filter", [this, FindSearchFunction]()
		{
			const UFunction* const Function = FindSearchFunction();
			if (!Function)
			{
				return;
			}

			const FProperty* const Param = Function->FindPropertyByName(TEXT("MinAverageRating"));
			if (!TestNotNull(TEXT("parameter"), Param))
			{
				return;
			}

			// An integer in the tool schema, so a host passes no fraction for it.
			TestNotNull(TEXT("integer"), CastField<FIntProperty>(Param));
			TestEqual(TEXT("default is no filter"), Function->GetMetaData(TEXT("CPP_Default_MinAverageRating")), TEXT("0"));
			TestEqual(TEXT("schema minimum"), Param->GetMetaData(TEXT("ClampMin")), TEXT("0"));
			TestEqual(TEXT("schema maximum"), Param->GetMetaData(TEXT("ClampMax")), TEXT("5"));

			const FString ToolTip = Param->GetMetaData(TEXT("ToolTip"));
			TestTrue(TEXT("says whole numbers"), ToolTip.Contains(TEXT("whole number from 1 to 5")));
			TestTrue(TEXT("says how to omit it"), ToolTip.Contains(TEXT("pass 0, for no rating filter")));
			TestTrue(TEXT("says how to ask for 4.5"), ToolTip.Contains(TEXT("pass 4, then keep only results whose rating is at least 4.5")));
		});

		It("adds MinAverageRating, then Tags, after every earlier parameter", [this, FindSearchFunction]()
		{
			// Appended, so that a C++ call written for the earlier parameters still means what it did.
			const UFunction* const Function = FindSearchFunction();
			if (!Function)
			{
				return;
			}

			TArray<FString> Params;
			for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					Params.Add(It->GetName());
				}
			}

			if (TestTrue(TEXT("has parameters"), Params.Num() >= 3))
			{
				TestEqual(TEXT("last"), Params.Last(), TEXT("Tags"));
				TestEqual(TEXT("rating before it"), Params[Params.Num() - 2], TEXT("MinAverageRating"));
				TestEqual(TEXT("licenses before that"), Params[Params.Num() - 3], TEXT("Licenses"));
			}
		});

		It("tells the agent not to claim a fraction the filter cannot apply", [this, FindSearchFunction]()
		{
			const UFunction* const Function = FindSearchFunction();
			if (!Function)
			{
				return;
			}

			const FString ToolTip = Function->GetMetaData(TEXT("ToolTip"));
			TestTrue(TEXT("whole numbers only"), ToolTip.Contains(TEXT("MinAverageRating takes whole numbers only")));
			TestTrue(TEXT("filters the fraction itself"), ToolTip.Contains(TEXT("keep only")));
			TestTrue(TEXT("never claims the fraction"), ToolTip.Contains(TEXT("never say the filter itself applied 4.5")));
			TestTrue(TEXT("pages only as far as needed"), ToolTip.Contains(TEXT("only as far as the user's request needs")));
		});

		It("rejects a rating outside 0 to 5 before any request", [this]()
		{
			// Matched on the message: the module lookup that follows also answers with an error, and the check
			// is only worth anything if it runs ahead of that and of the request.
			for (const int32 Rating : { -1, 6, 45 })
			{
				const TStrongObjectPtr<UAsyncFunctionResultString> Result(UFabToolset::SearchFabListings(
					TEXT("rock"), FString(), false, FString(), 12, FString(), FString(), FString(), FString(), FString(), FString(), Rating));
				const FString Error = Result.IsValid() ? Result->Error : FString();
				TestTrue(*FString::Printf(TEXT("%d rejected"), Rating), Error.Contains(TEXT("MinAverageRating must be a whole number from 1 to 5")));
				TestTrue(*FString::Printf(TEXT("%d explains 4.5"), Rating), Error.Contains(TEXT("pass 4")));
			}
		});

		It("gives search_fab_my_library the same whole-number MinAverageRating, after every earlier parameter", [this]()
		{
			const UFunction* const Function = UFabToolset::StaticClass()->FindFunctionByName(
				GET_FUNCTION_NAME_CHECKED(UFabToolset, SearchFabMyLibrary));
			if (!TestNotNull(TEXT("SearchFabMyLibrary"), Function))
			{
				return;
			}

			const FProperty* const Param = Function->FindPropertyByName(TEXT("MinAverageRating"));
			if (!TestNotNull(TEXT("parameter"), Param))
			{
				return;
			}

			TestNotNull(TEXT("integer"), CastField<FIntProperty>(Param));
			TestEqual(TEXT("default is no filter"), Function->GetMetaData(TEXT("CPP_Default_MinAverageRating")), TEXT("0"));
			TestEqual(TEXT("schema minimum"), Param->GetMetaData(TEXT("ClampMin")), TEXT("0"));
			TestEqual(TEXT("schema maximum"), Param->GetMetaData(TEXT("ClampMax")), TEXT("5"));
			TestTrue(TEXT("says the results carry no rating"), Param->GetMetaData(TEXT("ToolTip")).Contains(TEXT("These results carry no rating")));

			TArray<FString> Params;
			for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					Params.Add(It->GetName());
				}
			}

			if (TestTrue(TEXT("has parameters"), Params.Num() >= 2))
			{
				TestEqual(TEXT("last"), Params.Last(), TEXT("MinAverageRating"));
				TestEqual(TEXT("added since before it"), Params[Params.Num() - 2], TEXT("AddedSince"));
			}
		});

		It("rejects a library rating outside 0 to 5 before any request", [this]()
		{
			for (const int32 Rating : { -1, 6, 45 })
			{
				const TStrongObjectPtr<UAsyncFunctionResultString> Result(UFabToolset::SearchFabMyLibrary(
					TEXT("rock"), FString(), FString(), 12, FString(), FString(), FString(), FString(), FString(), FString(), FString(), FString(), Rating));
				const FString Error = Result.IsValid() ? Result->Error : FString();
				TestTrue(*FString::Printf(TEXT("%d rejected"), Rating), Error.Contains(TEXT("MinAverageRating must be a whole number from 1 to 5")));
			}
		});
	});

	Describe("Format routing", [this]()
	{
		It("installs the formats FabAssetInstaller has a workflow for", [this]()
		{
			for (const TCHAR* Format : { TEXT("unreal-engine"), TEXT("glb"), TEXT("gltf"), TEXT("fbx"), TEXT("converted-files"), TEXT("metahuman") })
			{
				TestTrue(Format, FabToolsetJson::IsInstallableFormat(Format));
			}

			TestFalse(TEXT("unity"), FabToolsetJson::IsInstallableFormat(TEXT("unity")));
			TestFalse(TEXT("usd"), FabToolsetJson::IsInstallableFormat(TEXT("usd")));
			TestFalse(TEXT("uefn"), FabToolsetJson::IsInstallableFormat(TEXT("uefn")));
		});

		It("routes Interchange files by their extension, including archives", [this]()
		{
			TestEqual(TEXT("glb"), FabToolsetJson::GetImportAssetType(TEXT("glb"), TEXT("Rock.glb")), TEXT("glb"));
			TestEqual(TEXT("upper case"), FabToolsetJson::GetImportAssetType(TEXT("fbx"), TEXT("Rock.FBX")), TEXT("fbx"));
			TestEqual(TEXT("archive keeps its format"), FabToolsetJson::GetImportAssetType(TEXT("fbx"), TEXT("Rock.zip")), TEXT("fbx"));
			TestTrue(TEXT("rar is not taken"), FabToolsetJson::GetImportAssetType(TEXT("gltf"), TEXT("Rock.rar")).IsEmpty());
		});

		It("routes each converted file by what it is, and leaves out what the editor cannot read", [this]()
		{
			// converted-files has no workflow of its own; its files are whatever Fab converted to.
			TestEqual(TEXT("glb"), FabToolsetJson::GetImportAssetType(TEXT("converted-files"), TEXT("x.glb")), TEXT("glb"));
			TestEqual(TEXT("archive"), FabToolsetJson::GetImportAssetType(TEXT("converted-files"), TEXT("x.zip")), TEXT("gltf"));
			TestTrue(TEXT("usdz"), FabToolsetJson::GetImportAssetType(TEXT("converted-files"), TEXT("x.usdz")).IsEmpty());
			TestTrue(TEXT("obj"), FabToolsetJson::GetImportAssetType(TEXT("converted-files"), TEXT("x.obj")).IsEmpty());
		});

		It("routes a MetaHuman file to the MetaHuman import", [this]()
		{
			TestEqual(TEXT("metahuman"), FabToolsetJson::GetImportAssetType(TEXT("metahuman"), TEXT("Groom.mhpkg")), TEXT("metahuman"));
		});

		It("routes nothing for the Unreal format, which installs from a manifest", [this]()
		{
			TestTrue(TEXT("unreal"), FabToolsetJson::GetImportAssetType(TEXT("unreal-engine"), TEXT("Pack.manifest")).IsEmpty());
		});
	});

	Describe("Install kind", [this]()
	{
		It("routes an asset pack to a content install", [this]()
		{
			TestTrue(TEXT("asset pack"),
				FabToolsetJson::GetInstallKind(TEXT("asset_pack")) == FabToolsetJson::EFabInstallKind::Content);
		});

		It("refuses a complete project, whose manifest the pack download rejects", [this]()
		{
			TestTrue(TEXT("complete project"),
				FabToolsetJson::GetInstallKind(TEXT("complete_project")) == FabToolsetJson::EFabInstallKind::Unsupported);
		});

		It("routes a code plugin to a plugin install", [this]()
		{
			// The distinction the whole parameter exists for: same resolved download, different
			// destination, and only this field says which.
			TestTrue(TEXT("code plugin"),
				FabToolsetJson::GetInstallKind(TEXT("code_plugin")) == FabToolsetJson::EFabInstallKind::Plugin);
		});

		It("reads the method regardless of case", [this]()
		{
			// Fab has spelled these in both cases across its APIs. The word selects the install.
			TestTrue(TEXT("upper case"),
				FabToolsetJson::GetInstallKind(TEXT("CODE_PLUGIN")) == FabToolsetJson::EFabInstallKind::Plugin);
			TestTrue(TEXT("mixed case"),
				FabToolsetJson::GetInstallKind(TEXT("Asset_Pack")) == FabToolsetJson::EFabInstallKind::Content);
		});

		It("refuses a method it does not know", [this]()
		{
			// Empty, a real but uninstallable method, and something invented. All three are the
			// caller not passing the field through, and all three have one remedy.
			TestTrue(TEXT("empty"),
				FabToolsetJson::GetInstallKind(FString()) == FabToolsetJson::EFabInstallKind::Unsupported);
			TestTrue(TEXT("engine"),
				FabToolsetJson::GetInstallKind(TEXT("engine")) == FabToolsetJson::EFabInstallKind::Unsupported);
			TestTrue(TEXT("invented"),
				FabToolsetJson::GetInstallKind(TEXT("plugin")) == FabToolsetJson::EFabInstallKind::Unsupported);
		});
	});

	Describe("Installability", [this]()
	{
		It("offers the Unreal format with the newest build the running engine can load", [this]()
		{
			const FabToolsetJson::FInstallability Latest =
				FabToolsetJson::GetInstallability(MakeInstallableOwned(), MakeEngine(6, 0));
			if (!TestEqual(TEXT("one option"), Latest.Options.Num(), 1))
			{
				return;
			}

			TestEqual(TEXT("format"), Latest.Options[0].AssetFormat, TEXT("unreal-engine"));
			TestEqual(TEXT("newest build"), Latest.Options[0].EngineVersion, TEXT("UE_5.6"));
			TestEqual(TEXT("method"), Latest.Options[0].DistributionMethod, TEXT("asset_pack"));

			// An editor between the two builds takes the one it can load, not the newest.
			const FabToolsetJson::FInstallability Between =
				FabToolsetJson::GetInstallability(MakeInstallableOwned(), MakeEngine(5, 5));
			if (TestEqual(TEXT("one option"), Between.Options.Num(), 1))
			{
				TestEqual(TEXT("the build this editor can load"), Between.Options[0].EngineVersion, TEXT("UE_5.5"));
			}
		});

		It("offers every installable format, and only those", [this]()
		{
			FFabOwnedListing Owned = MakeInstallableOwned();

			FFabCatalogAssetFormat Gltf;
			Gltf.Code = TEXT("gltf");
			Owned.AssetFormats.Add(Gltf);

			FFabCatalogAssetFormat MetaHuman;
			MetaHuman.Code = TEXT("metahuman");
			MetaHuman.EngineVersions = {TEXT("UE_5.6")};
			Owned.AssetFormats.Add(MetaHuman);

			FFabCatalogAssetFormat Unity;
			Unity.Code = TEXT("unity");
			Owned.AssetFormats.Add(Unity);

			const FabToolsetJson::FInstallability Result = FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0));
			if (!TestEqual(TEXT("three options"), Result.Options.Num(), 3))
			{
				return;
			}

			TestEqual(TEXT("gltf"), Result.Options[1].AssetFormat, TEXT("gltf"));
			TestTrue(TEXT("gltf needs no version"), Result.Options[1].EngineVersion.IsEmpty());
			TestTrue(TEXT("gltf needs no method"), Result.Options[1].DistributionMethod.IsEmpty());
			TestEqual(TEXT("metahuman"), Result.Options[2].AssetFormat, TEXT("metahuman"));
			TestEqual(TEXT("metahuman build"), Result.Options[2].EngineVersion, TEXT("UE_5.6"));
		});

		It("offers the formats in order of preference rather than Fab's", [this]()
		{
			// The agent installs the first option when the user names no format, and Fab lists fbx before gltf.
			// Fab's order here is fbx, converted-files, gltf, glb, unreal-engine.
			FFabOwnedListing Owned = MakeInstallableOwned();
			for (const TCHAR* Code : {TEXT("glb"), TEXT("gltf"), TEXT("converted-files"), TEXT("fbx")})
			{
				FFabCatalogAssetFormat Format;
				Format.Code = Code;
				Owned.AssetFormats.Insert(Format, 0);
			}

			TArray<FString> Order;
			for (const FabToolsetJson::FInstallOption& Option : FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0)).Options)
			{
				Order.Add(Option.AssetFormat);
			}

			// Sensitive, because install_fab_listing takes the codes only as written.
			TestEqualSensitive(TEXT("order"), FString::Join(Order, TEXT(",")), TEXT("unreal-engine,glb,gltf,fbx,converted-files"));
		});

		It("offers a Megascans listing gltf in place of the other Interchange formats", [this]()
		{
			// Only gltf reaches the Megascans import, which builds the materials. fbx imports the mesh
			// with untextured ones.
			FFabCatalogAssetFormat Fbx;
			Fbx.Code = TEXT("fbx");

			FFabCatalogAssetFormat Gltf;
			Gltf.Code = TEXT("gltf");

			FFabOwnedListing Owned = MakeUnityOnlyOwned();
			Owned.AssetFormats = {Fbx, Gltf};
			Owned.bIsQuixel = true;

			const FabToolsetJson::FInstallability Megascans = FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0));
			if (TestEqual(TEXT("one option"), Megascans.Options.Num(), 1))
			{
				TestEqual(TEXT("gltf"), Megascans.Options[0].AssetFormat, TEXT("gltf"));
			}

			// With no gltf there is nothing better to offer, so fbx stays.
			Owned.AssetFormats = {Fbx};
			TestEqual(TEXT("fbx kept without gltf"), FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0)).Options.Num(), 1);

			// Nor when gltf is listed but not offered, here for an engine newer than the editor.
			FFabCatalogAssetFormat SkippedGltf = Gltf;
			SkippedGltf.EngineVersions = {TEXT("UE_9.0")};
			Owned.AssetFormats = {Fbx, SkippedGltf};
			const FabToolsetJson::FInstallability Skipped = FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0));
			if (TestEqual(TEXT("fbx kept when gltf is skipped"), Skipped.Options.Num(), 1))
			{
				TestEqual(TEXT("fbx"), Skipped.Options[0].AssetFormat, TEXT("fbx"));
			}

			Owned.AssetFormats = {Fbx, Gltf};
			Owned.bIsQuixel = false;
			TestEqual(TEXT("another seller keeps both"), FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0)).Options.Num(), 2);
		});

		It("offers MetaHuman without a version when Fab lists none", [this]()
		{
			FFabCatalogAssetFormat MetaHuman;
			MetaHuman.Code = TEXT("metahuman");

			FFabOwnedListing Owned = MakeUnityOnlyOwned();
			Owned.AssetFormats = {MetaHuman};

			const FabToolsetJson::FInstallability Result = FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0));
			if (TestEqual(TEXT("one option"), Result.Options.Num(), 1))
			{
				TestTrue(TEXT("no version"), Result.Options[0].EngineVersion.IsEmpty());
			}
		});

		It("still offers the other formats when every Unreal build is for a newer engine", [this]()
		{
			FFabOwnedListing Owned = MakeInstallableOwned();

			FFabCatalogAssetFormat Glb;
			Glb.Code = TEXT("glb");
			Owned.AssetFormats.Add(Glb);

			const FabToolsetJson::FInstallability Result = FabToolsetJson::GetInstallability(Owned, MakeEngine(5, 4));
			if (TestEqual(TEXT("one option"), Result.Options.Num(), 1))
			{
				TestEqual(TEXT("glb only"), Result.Options[0].AssetFormat, TEXT("glb"));
			}
		});

		It("offers a code plugin only with a build for the running engine", [this]()
		{
			// Compiled modules built for 5.6 do not load in 5.7, unlike content.
			const FabToolsetJson::FInstallability Newer =
				FabToolsetJson::GetInstallability(MakeOwnedWithDistributionMethod(TEXT("code_plugin")), MakeEngine(5, 7));
			TestFalse(TEXT("not installable on a newer engine"), Newer.IsInstallable());
			TestTrue(TEXT("says why"), Newer.Reason.Contains(TEXT("no build for this editor")));

			const FabToolsetJson::FInstallability Exact =
				FabToolsetJson::GetInstallability(MakeOwnedWithDistributionMethod(TEXT("code_plugin")), MakeEngine(5, 6));
			if (TestEqual(TEXT("one option"), Exact.Options.Num(), 1))
			{
				TestEqual(TEXT("the matching build"), Exact.Options[0].EngineVersion, TEXT("UE_5.6"));
			}
		});

		It("gives the Unreal reason when that was the only format", [this]()
		{
			const FabToolsetJson::FInstallability Newer =
				FabToolsetJson::GetInstallability(MakeInstallableOwned(), MakeEngine(5, 4));
			TestFalse(TEXT("not installable"), Newer.IsInstallable());
			TestTrue(TEXT("says why"), Newer.Reason.Contains(TEXT("newer")));

			const FabToolsetJson::FInstallability Engine =
				FabToolsetJson::GetInstallability(MakeOwnedWithDistributionMethod(TEXT("engine")), MakeEngine(6, 0));
			TestTrue(TEXT("engine installation"), Engine.Reason.Contains(TEXT("installation")));

			const FabToolsetJson::FInstallability Project =
				FabToolsetJson::GetInstallability(MakeOwnedWithDistributionMethod(TEXT("complete_project")), MakeEngine(6, 0));
			TestFalse(TEXT("complete project not installable"), Project.IsInstallable());
			TestTrue(TEXT("complete project"), Project.Reason.Contains(TEXT("complete project")));
		});

		It("says no version is readable rather than calling every build newer", [this]()
		{
			// The selection skips spellings it cannot read as well as builds that are too new. For a
			// list it cannot read at all, "every build is newer" would be the opposite of the truth.
			FFabOwnedListing Unreal = MakeInstallableOwned();
			Unreal.AssetFormats[0].EngineVersions = {TEXT("UE_5.0EA")};

			const FabToolsetJson::FInstallability UnrealResult = FabToolsetJson::GetInstallability(Unreal, MakeEngine(6, 0));
			TestFalse(TEXT("not installable"), UnrealResult.IsInstallable());
			TestTrue(TEXT("says none is readable"), UnrealResult.Reason.Contains(TEXT("no engine version this editor can read")));
			TestFalse(TEXT("does not say newer"), UnrealResult.Reason.Contains(TEXT("newer")));

			// MetaHuman can be requested without a version, so an unreadable list rules nothing out
			// and the format is offered the way it is when Fab lists none.
			FFabCatalogAssetFormat MetaHuman;
			MetaHuman.Code = TEXT("metahuman");
			MetaHuman.EngineVersions = {TEXT("UE_5.0EA")};

			FFabOwnedListing MetaHumanOwned = MakeUnityOnlyOwned();
			MetaHumanOwned.AssetFormats = {MetaHuman};

			const FabToolsetJson::FInstallability MetaHumanResult = FabToolsetJson::GetInstallability(MetaHumanOwned, MakeEngine(6, 0));
			if (TestEqual(TEXT("one option"), MetaHumanResult.Options.Num(), 1))
			{
				TestTrue(TEXT("no version"), MetaHumanResult.Options[0].EngineVersion.IsEmpty());
			}
		});

		It("gives the MetaHuman reason when that was the only installable format", [this]()
		{
			// Skipped for its engine just as the Unreal format can be. Saying the listing has none of
			// the installable formats would send the user looking for a format it does have.
			FFabCatalogAssetFormat MetaHuman;
			MetaHuman.Code = TEXT("metahuman");
			MetaHuman.EngineVersions = {TEXT("UE_5.7")};

			FFabOwnedListing Owned = MakeUnityOnlyOwned();
			Owned.AssetFormats.Add(MetaHuman);

			const FabToolsetJson::FInstallability Result = FabToolsetJson::GetInstallability(Owned, MakeEngine(5, 6));
			TestFalse(TEXT("not installable"), Result.IsInstallable());
			TestTrue(TEXT("names MetaHuman"), Result.Reason.Contains(TEXT("MetaHuman")));
			TestTrue(TEXT("says why"), Result.Reason.Contains(TEXT("newer")));

			// Listed first on purpose: the Unreal format's reason is kept whichever order they arrive in.
			FFabOwnedListing Both = MakeInstallableOwned();
			Both.AssetFormats.Insert(MetaHuman, 0);

			const FabToolsetJson::FInstallability BothResult = FabToolsetJson::GetInstallability(Both, MakeEngine(5, 4));
			TestTrue(TEXT("unreal reason kept"), BothResult.Reason.Contains(TEXT("Unreal Engine")));
		});

		It("gives a reason when none of the formats installs", [this]()
		{
			const FabToolsetJson::FInstallability Result =
				FabToolsetJson::GetInstallability(MakeUnityOnlyOwned(), MakeEngine(6, 0));
			TestFalse(TEXT("not installable"), Result.IsInstallable());
			TestTrue(TEXT("names the formats that do"), Result.Reason.Contains(TEXT("metahuman")));
		});

		It("says a listing is no longer live rather than blaming its formats", [this]()
		{
			// Live responses carry exactly this: an owned entry whose listing is withdrawn, with no
			// formats and no thumbnails.
			FFabOwnedListing Owned = MakeUnityOnlyOwned();
			Owned.AssetFormats.Reset();
			Owned.bIsActiveInLive = false;

			const FabToolsetJson::FInstallability Result = FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0));
			TestTrue(TEXT("says why"), Result.Reason.Contains(TEXT("no longer live")));
		});

		It("gives a reason when Fab offers no download", [this]()
		{
			FFabOwnedListing Owned = MakeInstallableOwned();
			Owned.bCanRequestDownloadUrl = false;

			const FabToolsetJson::FInstallability Result = FabToolsetJson::GetInstallability(Owned, MakeEngine(6, 0));
			TestFalse(TEXT("not installable"), Result.IsInstallable());
			TestTrue(TEXT("says why"), Result.Reason.Contains(TEXT("download")));
			// Fab also reports this for a while after the item is added to the library.
			TestTrue(TEXT("says it may still be syncing"), Result.Reason.Contains(TEXT("syncing")));
		});
	});

	Describe("Library results", [this]()
	{
		It("carries each option's arguments beside the listing id and title", [this]()
		{
			// The model cannot construct or guess these, so a result that drops one strands the
			// asset: there is no other way back to it.
			FFabOwnedListingPage Page;
			Page.Listings.Add(MakeInstallableOwned());

			const TSharedPtr<FJsonObject> Result =
				FirstResultOf(FabToolsetJson::SerializeOwnedListingPage(TEXT("maple"), Page, MakeEngine(6, 0)));
			if (!Result)
			{
				return;
			}

			TestEqual(TEXT("listingId"), Result->GetStringField(TEXT("listingId")), TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125"));
			TestEqual(TEXT("title"), Result->GetStringField(TEXT("title")), TEXT("Norway Maple"));
			TestTrue(TEXT("installable"), Result->GetBoolField(TEXT("installable")));
			TestTrue(TEXT("owned"), Result->GetBoolField(TEXT("owned")));

			const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
			if (!Result->TryGetArrayField(TEXT("installOptions"), Options))
			{
				AddError(TEXT("installOptions missing."));
				return;
			}

			// TestEqual has already reported a wrong count, so the array is not called missing too.
			if (!TestEqual(TEXT("one option"), Options->Num(), 1))
			{
				return;
			}

			const TSharedPtr<FJsonObject> Option = (*Options)[0]->AsObject();
			TestEqual(TEXT("assetFormat"), Option->GetStringField(TEXT("assetFormat")), TEXT("unreal-engine"));
			TestEqual(TEXT("engineVersion"), Option->GetStringField(TEXT("engineVersion")), TEXT("UE_5.6"));
			TestEqual(TEXT("distributionMethod"), Option->GetStringField(TEXT("distributionMethod")), TEXT("asset_pack"));
			TestFalse(TEXT("no reason beside options"), Result->HasField(TEXT("notInstallableReason")));
		});

		It("carries the seller id and license slugs the library filters take", [this]()
		{
			FFabOwnedListing Owned = MakeInstallableOwned();
			Owned.SellerId = TEXT("s1");
			Owned.LicenseSlugs = {TEXT("professional")};

			FFabOwnedListingPage Page;
			Page.Listings.Add(Owned);
			Page.Listings.Add(MakeUnityOnlyOwned());

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeOwnedListingPage(FString(), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>& Results = Root->GetArrayField(TEXT("results"));
			if (!TestEqual(TEXT("two results"), Results.Num(), 2))
			{
				return;
			}

			const TSharedPtr<FJsonObject> WithBoth = Results[0]->AsObject();
			TestEqual(TEXT("sellerId"), WithBoth->GetStringField(TEXT("sellerId")), TEXT("s1"));
			const TArray<TSharedPtr<FJsonValue>>& Licenses = WithBoth->GetArrayField(TEXT("licenses"));
			TestTrue(TEXT("licenses"), Licenses.Num() == 1 && Licenses[0]->AsString() == TEXT("professional"));

			// Absent rather than empty, so that neither reads as a value to filter on.
			const TSharedPtr<FJsonObject> WithNeither = Results[1]->AsObject();
			TestFalse(TEXT("no sellerId"), WithNeither->HasField(TEXT("sellerId")));
			TestFalse(TEXT("no licenses"), WithNeither->HasField(TEXT("licenses")));
		});

		It("carries the listing's Fab page only when Fab gives one", [this]()
		{
			// The link a caller names the result with, without asking listing detail for each one.
			FFabOwnedListing Linked = MakeInstallableOwned();
			Linked.FabUrl = TEXT("https://www.fab.com/listings/ac91908b-5c8b-4073-b4e0-d60c18798125");

			FFabOwnedListingPage Page;
			Page.Listings.Add(Linked);
			Page.Listings.Add(MakeUnityOnlyOwned());

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeOwnedListingPage(FString(), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>& Results = Root->GetArrayField(TEXT("results"));
			if (!TestEqual(TEXT("two results"), Results.Num(), 2))
			{
				return;
			}

			// Sensitive, because the path of a URL can be case-sensitive.
			TestEqualSensitive(TEXT("linked"), Results[0]->AsObject()->GetStringField(TEXT("fabUrl")),
				TEXT("https://www.fab.com/listings/ac91908b-5c8b-4073-b4e0-d60c18798125"));

			// Absent rather than empty, so that nothing reads as a link to copy.
			TestFalse(TEXT("unlinked"), Results[1]->AsObject()->HasField(TEXT("fabUrl")));
		});

		It("carries the Unreal format's target platforms when Fab lists them", [this]()
		{
			FFabOwnedListing Owned = MakeInstallableOwned();
			Owned.AssetFormats[0].TargetPlatforms = {TEXT("Windows"), TEXT("Mac")};

			FFabOwnedListingPage Page;
			Page.Listings.Add(Owned);
			Page.Listings.Add(MakeInstallableOwned());

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeOwnedListingPage(FString(), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>& Results = Root->GetArrayField(TEXT("results"));
			if (!TestEqual(TEXT("two results"), Results.Num(), 2))
			{
				return;
			}

			TArray<FString> Platforms;
			TestTrue(TEXT("platforms"), Results[0]->AsObject()->TryGetStringArrayField(TEXT("targetPlatforms"), Platforms));
			TestEqual(TEXT("as listed"), Platforms, TArray<FString>{TEXT("Windows"), TEXT("Mac")});
			TestFalse(TEXT("none invented"), Results[1]->AsObject()->HasField(TEXT("targetPlatforms")));
		});

		It("leaves out the fields a format does not take", [this]()
		{
			// An empty engineVersion on a glb option would be passed straight back.
			FFabCatalogAssetFormat Glb;
			Glb.Code = TEXT("glb");

			FFabOwnedListing Owned = MakeUnityOnlyOwned();
			Owned.AssetFormats = {Glb};

			FFabOwnedListingPage Page;
			Page.Listings.Add(Owned);

			const TSharedPtr<FJsonObject> Result =
				FirstResultOf(FabToolsetJson::SerializeOwnedListingPage(FString(), Page, MakeEngine(6, 0)));
			if (!Result)
			{
				// FirstResultOf has already reported why.
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
			if (!Result->TryGetArrayField(TEXT("installOptions"), Options) || Options->IsEmpty())
			{
				AddError(TEXT("installOptions missing."));
				return;
			}

			const TSharedPtr<FJsonObject> Option = (*Options)[0]->AsObject();
			TestFalse(TEXT("no engineVersion"), Option->HasField(TEXT("engineVersion")));
			TestFalse(TEXT("no distributionMethod"), Option->HasField(TEXT("distributionMethod")));
		});

		It("gives a reason and no options when a result does not install", [this]()
		{
			FFabOwnedListingPage Page;
			Page.Listings.Add(MakeUnityOnlyOwned());

			const TSharedPtr<FJsonObject> Result =
				FirstResultOf(FabToolsetJson::SerializeOwnedListingPage(FString(), Page, MakeEngine(6, 0)));
			if (!Result)
			{
				return;
			}

			TestFalse(TEXT("not installable"), Result->GetBoolField(TEXT("installable")));
			TestFalse(TEXT("reason given"), Result->GetStringField(TEXT("notInstallableReason")).IsEmpty());
			TestFalse(TEXT("no installOptions"), Result->HasField(TEXT("installOptions")));
		});

		It("carries no total, and routes the caller to install", [this]()
		{
			// The endpoint reports no count, so any number in the payload would be one a caller
			// could repeat to the user as the size of their library.
			FFabOwnedListingPage Page;
			Page.Listings.Add(MakeInstallableOwned());
			Page.Listings.Add(MakeUnityOnlyOwned());

			const TSharedPtr<FJsonObject> Root =
				ParseObject(FabToolsetJson::SerializeOwnedListingPage(TEXT("maple"), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			TestEqual(TEXT("query and results only"), Root->Values.Num(), 2);
			TestEqual(TEXT("results"), Root->GetArrayField(TEXT("results")).Num(), 2);
		});
	});

	Describe("Catalog results", [this]()
	{
		It("carries the arguments to install each format this editor can install", [this]()
		{
			// A free listing installs straight from this result, so the options carry everything
			// install_fab_listing takes, as a library result's do.
			FFabCatalogAssetFormat Unreal;
			Unreal.Code = TEXT("unreal-engine");
			Unreal.EngineVersions = {TEXT("UE_5.6")};
			Unreal.DistributionMethod = TEXT("asset_pack");

			FFabCatalogAssetFormat Unity;
			Unity.Code = TEXT("unity");

			FFabCatalogAssetFormat Fbx;
			Fbx.Code = TEXT("fbx");

			FFabCatalogListing Listing;
			Listing.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			Listing.Title = TEXT("Medieval Village Pack");
			Listing.AssetFormats = {Unreal, Unity, Fbx};

			FFabCatalogPage Page;
			Page.Listings.Add(Listing);

			const TSharedPtr<FJsonObject> Result =
				FirstResultOf(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
			if (!Result || !Result->TryGetArrayField(TEXT("installOptions"), Options))
			{
				AddError(TEXT("installOptions missing."));
				return;
			}

			TMap<FString, TSharedPtr<FJsonObject>> OptionsByFormat;
			for (const TSharedPtr<FJsonValue>& Value : *Options)
			{
				const TSharedPtr<FJsonObject> Option = Value->AsObject();
				OptionsByFormat.Add(Option->GetStringField(TEXT("assetFormat")), Option);
			}

			TestEqual(TEXT("two of three"), OptionsByFormat.Num(), 2);
			TestTrue(TEXT("fbx"), OptionsByFormat.Contains(TEXT("fbx")));
			if (const TSharedPtr<FJsonObject>* UnrealOption = OptionsByFormat.Find(TEXT("unreal-engine")))
			{
				TestEqual(TEXT("engineVersion"), (*UnrealOption)->GetStringField(TEXT("engineVersion")), TEXT("UE_5.6"));
				TestEqual(TEXT("distributionMethod"), (*UnrealOption)->GetStringField(TEXT("distributionMethod")), TEXT("asset_pack"));
			}
			else
			{
				AddError(TEXT("No unreal-engine option."));
			}
		});

		It("carries engine versions, target platforms and distribution method from the Unreal format", [this]()
		{
			FFabCatalogAssetFormat Unreal;
			Unreal.Code = TEXT("unreal-engine");
			Unreal.EngineVersions = {TEXT("UE_5.5"), TEXT("UE_5.6")};
			Unreal.TargetPlatforms = {TEXT("Windows"), TEXT("Linux")};
			Unreal.DistributionMethod = TEXT("asset_pack");

			FFabCatalogListing Listing;
			Listing.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			Listing.AssetFormats = {Unreal};

			FFabCatalogPage Page;
			Page.Listings.Add(Listing);

			const TSharedPtr<FJsonObject> Result =
				FirstResultOf(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			if (!Result)
			{
				return;
			}

			TArray<FString> Versions;
			TArray<FString> Platforms;
			TestTrue(TEXT("versions"), Result->TryGetStringArrayField(TEXT("engineVersions"), Versions));
			TestTrue(TEXT("platforms"), Result->TryGetStringArrayField(TEXT("targetPlatforms"), Platforms));
			// Sensitive, because FFabEngineVersion::Parse reads the UE_ prefix only as written.
			TestEqualSensitive(TEXT("versions as listed"), FString::Join(Versions, TEXT(",")), TEXT("UE_5.5,UE_5.6"));
			TestEqual(TEXT("platforms as listed"), Platforms, TArray<FString>{TEXT("Windows"), TEXT("Linux")});
			TestEqual(TEXT("method"), Result->GetStringField(TEXT("distributionMethod")), TEXT("asset_pack"));
		});

		It("states an empty list rather than leaving the field out", [this]()
		{
			// "None of these installs" is the answer a caller is looking for.
			FFabCatalogAssetFormat Unity;
			Unity.Code = TEXT("unity");

			FFabCatalogListing Listing;
			Listing.Uid = TEXT("77ee88ff-9900-4122-8334-455667788990");
			Listing.AssetFormats = {Unity};

			FFabCatalogPage Page;
			Page.Listings.Add(Listing);

			const TSharedPtr<FJsonObject> Result =
				FirstResultOf(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
			TestTrue(TEXT("present"), Result && Result->TryGetArrayField(TEXT("installOptions"), Options));
			TestTrue(TEXT("empty"), Options && Options->IsEmpty());
		});

		It("lists each license by name and id, and nothing else", [this]()
		{
			FFabCatalogLicense License;
			License.Uid = TEXT("l1");
			License.Name = TEXT("CC-BY");

			FFabCatalogListing Listing;
			Listing.Uid = TEXT("a1");
			Listing.Licenses.Add(License);

			FFabCatalogPage Page;
			Page.Listings.Add(Listing);

			const TSharedPtr<FJsonObject> Result =
				FirstResultOf(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			const TArray<TSharedPtr<FJsonValue>>* Licenses = nullptr;
			if (!Result || !Result->TryGetArrayField(TEXT("licenses"), Licenses) || Licenses == nullptr)
			{
				AddError(TEXT("licenses missing."));
				return;
			}

			if (!TestEqual(TEXT("one license"), Licenses->Num(), 1))
			{
				return;
			}

			const TSharedPtr<FJsonObject> LicenseJson = (*Licenses)[0]->AsObject();
			TestEqual(TEXT("name"), LicenseJson->GetStringField(TEXT("name")), TEXT("CC-BY"));
			TestEqual(TEXT("id"), LicenseJson->GetStringField(TEXT("licenseId")), TEXT("l1"));
			TestEqual(TEXT("nothing else"), LicenseJson->Values.Num(), 2);
			TestFalse(TEXT("no price"), Result->HasField(TEXT("startingPrice")));
		});

		It("reports whether each listing is free", [this]()
		{
			FFabCatalogListing Paid;
			Paid.Uid = TEXT("a1");

			FFabCatalogListing Free;
			Free.Uid = TEXT("a2");
			Free.bIsFree = true;

			FFabCatalogPage Page;
			Page.Listings = {Paid, Free};

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>& Results = Root->GetArrayField(TEXT("results"));
			if (!TestEqual(TEXT("two results"), Results.Num(), 2))
			{
				return;
			}

			// TryGet, because GetBoolField also reads a missing field as false.
			bool bPaidFree = true;
			TestTrue(TEXT("paid"), Results[0]->AsObject()->TryGetBoolField(TEXT("free"), bPaidFree) && !bPaidFree);
			TestTrue(TEXT("free"), Results[1]->AsObject()->GetBoolField(TEXT("free")));
		});

		It("carries the seller id the seller filters take, and only when Fab sent one", [this]()
		{
			FFabCatalogListing WithSeller;
			WithSeller.Uid = TEXT("a1");
			WithSeller.SellerId = TEXT("s1");

			FFabCatalogListing WithoutSeller;
			WithoutSeller.Uid = TEXT("a2");

			FFabCatalogPage Page;
			Page.Listings = {WithSeller, WithoutSeller};

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>& Results = Root->GetArrayField(TEXT("results"));
			if (!TestEqual(TEXT("two results"), Results.Num(), 2))
			{
				return;
			}

			TestEqual(TEXT("sellerId"), Results[0]->AsObject()->GetStringField(TEXT("sellerId")), TEXT("s1"));
			// Absent rather than empty, so that it does not read as a value to filter on.
			TestFalse(TEXT("no sellerId"), Results[1]->AsObject()->HasField(TEXT("sellerId")));
		});

		It("carries the listing's fabUrl, and no link when Fab gave none", [this]()
		{
			FFabCatalogListing Linked;
			Linked.Uid = TEXT("a1");
			Linked.FabUrl = TEXT("https://www.fab.com/listings/a1");

			FFabCatalogListing Unlinked;
			Unlinked.Uid = TEXT("a2");

			FFabCatalogPage Page;
			Page.Listings = {Linked, Unlinked};

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>& Results = Root->GetArrayField(TEXT("results"));
			if (!TestEqual(TEXT("two results"), Results.Num(), 2))
			{
				return;
			}

			TestEqual(TEXT("linked"), Results[0]->AsObject()->GetStringField(TEXT("fabUrl")), TEXT("https://www.fab.com/listings/a1"));
			TestFalse(TEXT("unlinked"), Results[1]->AsObject()->HasField(TEXT("fabUrl")));
		});

		It("gives a clear thumbnail, and a mature listing only Fab's blurred copy", [this]()
		{
			// Fab lists the blurred 144px copy first, as it does for every image.
			const TArray<FFabCatalogThumbnail> Sizes = {
				{TEXT("https://media.example/blurred-144.jpg"), 144, 81},
				{TEXT("https://media.example/clear-160.jpg"), 160, 90}};

			FFabCatalogListing Normal;
			Normal.Uid = TEXT("a1");
			Normal.Thumbnails = Sizes;

			FFabCatalogListing Mature;
			Mature.Uid = TEXT("a2");
			Mature.bIsMature = true;
			Mature.Thumbnails = Sizes;

			FFabCatalogListing MatureWithoutBlurredCopy;
			MatureWithoutBlurredCopy.Uid = TEXT("a3");
			MatureWithoutBlurredCopy.bIsMature = true;
			MatureWithoutBlurredCopy.Thumbnails = {{TEXT("https://media.example/original.jpg"), 1920, 1080}};

			FFabCatalogPage Page;
			Page.Listings = {Normal, Mature, MatureWithoutBlurredCopy};

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));
			if (!Root)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			const TArray<TSharedPtr<FJsonValue>>& Results = Root->GetArrayField(TEXT("results"));
			if (!TestEqual(TEXT("three results"), Results.Num(), 3))
			{
				return;
			}

			TestEqual(TEXT("normal"), Results[0]->AsObject()->GetStringField(TEXT("thumbnailUrl")), TEXT("https://media.example/clear-160.jpg"));
			TestEqual(TEXT("mature"), Results[1]->AsObject()->GetStringField(TEXT("thumbnailUrl")), TEXT("https://media.example/blurred-144.jpg"));
			// No thumbnail rather than a clear image of 18+ content.
			TestFalse(TEXT("mature, no blurred copy"), Results[2]->AsObject()->HasField(TEXT("thumbnailUrl")));
		});

		It("leaves the cursor out on the last page", [this]()
		{
			FFabCatalogPage Page;
			const TSharedPtr<FJsonObject> LastPage = ParseObject(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));

			Page.NextCursor = TEXT("bz0x");
			const TSharedPtr<FJsonObject> MorePages = ParseObject(FabToolsetJson::SerializeCatalogPage(FString(), Page, MakeEngine(6, 0)));

			if (!LastPage || !MorePages)
			{
				AddError(TEXT("The serialized page was not readable JSON."));
				return;
			}

			TestFalse(TEXT("no cursor"), LastPage->HasField(TEXT("nextCursor")));
			// Sensitive, because Fab must get the cursor back exactly as it sent it.
			TestEqualSensitive(TEXT("cursor passed through"), MorePages->GetStringField(TEXT("nextCursor")), TEXT("bz0x"));
		});
	});

	Describe("Listing details", [this]()
	{
		It("bounds a long description and says it did", [this]()
		{
			FFabListingDetail Detail;
			Detail.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");

			FString Description;
			while (Description.Len() < 5000)
			{
				Description += TEXT("modular medieval buildings ");
			}
			Detail.Description = Description;

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			if (!Root)
			{
				AddError(TEXT("The detail result was not readable JSON."));
				return;
			}

			const FString Bounded = Root->GetStringField(TEXT("description"));
			TestTrue(TEXT("shortened"), Bounded.Len() < Description.Len());
			TestTrue(TEXT("says so"), Root->GetBoolField(TEXT("descriptionTruncated")));
			TestFalse(TEXT("no trailing space"), Bounded.EndsWith(TEXT(" ")));

			// A hard cut at the bound ends inside "medieval", so only the text after the cut shows a whole word.
			TestEqual(TEXT("ends on a whole word"), Description.Mid(Bounded.Len(), 1), TEXT(" "));
		});

		It("cuts a long description at a line break too", [this]()
		{
			// Seven characters a line, so the length bound falls inside a word.
			FFabListingDetail Detail;
			Detail.Uid = TEXT("a1");
			while (Detail.Description.Len() < 5000)
			{
				Detail.Description += TEXT("abcdef\n");
			}

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			if (!Root)
			{
				AddError(TEXT("The detail result was not readable JSON."));
				return;
			}

			TestTrue(TEXT("ends on a whole word"), Root->GetStringField(TEXT("description")).EndsWith(TEXT("abcdef")));
		});

		It("keeps a surrogate pair whole where a description is cut without a space", [this]()
		{
			// Text with no space near the limit keeps the hard cut, and the first half of a pair alone
			// is not a character. The limit is read back from a description that has to be cut rather
			// than repeated here.
			FFabListingDetail Probe;
			Probe.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			Probe.Description = FString::ChrN(4000, TEXT('a'));
			const TSharedPtr<FJsonObject> ProbeRoot = ParseObject(FabToolsetJson::SerializeListingDetail(Probe));
			if (!ProbeRoot)
			{
				AddError(TEXT("The listing detail was not readable JSON."));
				return;
			}
			const int32 Limit = ProbeRoot->GetStringField(TEXT("description")).Len();

			FString Pair;
			Pair.AppendChar(static_cast<TCHAR>(0xD83D));
			Pair.AppendChar(static_cast<TCHAR>(0xDE00));

			FFabListingDetail Detail = Probe;
			Detail.Description = FString::ChrN(Limit - 1, TEXT('a')) + Pair + FString::ChrN(100, TEXT('a'));

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			if (!Root)
			{
				AddError(TEXT("The listing detail was not readable JSON."));
				return;
			}

			TestEqual(TEXT("pair dropped when only half fits"),
				Root->GetStringField(TEXT("description")), FString::ChrN(Limit - 1, TEXT('a')));
			TestTrue(TEXT("marked as cut"), Root->GetBoolField(TEXT("descriptionTruncated")));
		});

		It("reports both AI flags whether or not they are set", [this]()
		{
			FFabListingDetail Detail;
			Detail.Uid = TEXT("a1");
			const TSharedPtr<FJsonObject> Unset = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));

			Detail.bIsAiForbidden = true;
			Detail.bIsAiGenerated = true;
			const TSharedPtr<FJsonObject> Set = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));

			if (!Unset || !Set)
			{
				AddError(TEXT("The detail result was not readable JSON."));
				return;
			}

			bool bValue = true;
			TestTrue(TEXT("training forbidden sent when false"), Unset->TryGetBoolField(TEXT("aiTrainingForbidden"), bValue) && !bValue);
			bValue = true;
			TestTrue(TEXT("generated sent when false"), Unset->TryGetBoolField(TEXT("aiGenerated"), bValue) && !bValue);
			TestTrue(TEXT("training forbidden"), Set->GetBoolField(TEXT("aiTrainingForbidden")));
			TestTrue(TEXT("generated"), Set->GetBoolField(TEXT("aiGenerated")));
		});

		It("prices each license on its own, and only a paid one Fab priced in a named currency", [this]()
		{
			FFabLicensePrice SalePrice;
			SalePrice.CurrencyCode = TEXT("EUR");
			SalePrice.Price = 11.35;
			SalePrice.DiscountedPrice = 9.08;
			SalePrice.DiscountPercentage = 20;
			SalePrice.EffectiveDiscountPercentage = 13;
			SalePrice.LowestPriorPrice = 10.5;
			SalePrice.DiscountEndDate = TEXT("2026-11-03T00:00:00Z");

			FFabLicensePrice ListPrice;
			ListPrice.CurrencyCode = TEXT("EUR");
			ListPrice.Price = 53.44;
			ListPrice.DiscountedPrice = 53.44;

			FFabLicensePrice ZeroPrice;
			ZeroPrice.CurrencyCode = TEXT("EUR");

			FFabLicensePrice NoCurrency = ListPrice;
			NoCurrency.CurrencyCode.Reset();

			FFabListingDetail Detail;
			Detail.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			Detail.Licenses.SetNum(5);
			Detail.Licenses[0].Price = SalePrice;
			Detail.Licenses[1].Price = ListPrice;
			Detail.Licenses[2].bIsFree = true;
			Detail.Licenses[2].Price = ZeroPrice;
			Detail.Licenses[4].Price = NoCurrency;

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			const TArray<TSharedPtr<FJsonValue>>* Licenses = nullptr;
			if (!Root || !Root->TryGetArrayField(TEXT("licenses"), Licenses) || Licenses == nullptr)
			{
				AddError(TEXT("licenses missing."));
				return;
			}

			if (!TestEqual(TEXT("five licenses"), Licenses->Num(), 5))
			{
				return;
			}

			const TSharedPtr<FJsonObject> OnSale = (*Licenses)[0]->AsObject();
			TestFalse(TEXT("on sale: not free"), OnSale->GetBoolField(TEXT("free")));
			TestEqual(TEXT("on sale: price"), OnSale->GetNumberField(TEXT("price")), 11.35);
			TestEqual(TEXT("on sale: currency"), OnSale->GetStringField(TEXT("priceCurrency")), TEXT("EUR"));
			TestEqual(TEXT("on sale: discounted"), OnSale->GetNumberField(TEXT("discountedPrice")), 9.08);
			TestEqual(TEXT("on sale: discount"), OnSale->GetNumberField(TEXT("discountPercentage")), 20.0);
			TestEqual(TEXT("on sale: effective"), OnSale->GetNumberField(TEXT("effectiveDiscountPercentage")), 13.0);
			TestEqual(TEXT("on sale: lowest prior"), OnSale->GetNumberField(TEXT("lowestPriorPrice")), 10.5);
			TestEqual(TEXT("on sale: ends"), OnSale->GetStringField(TEXT("discountEndDate")), TEXT("2026-11-03T00:00:00Z"));

			const TSharedPtr<FJsonObject> FullPrice = (*Licenses)[1]->AsObject();
			TestEqual(TEXT("full price: price"), FullPrice->GetNumberField(TEXT("price")), 53.44);
			TestFalse(TEXT("full price: no sale"), FullPrice->HasField(TEXT("discountedPrice")));
			TestFalse(TEXT("full price: no discount"), FullPrice->HasField(TEXT("discountPercentage")));
			TestFalse(TEXT("full price: no end"), FullPrice->HasField(TEXT("discountEndDate")));

			const TSharedPtr<FJsonObject> Free = (*Licenses)[2]->AsObject();
			TestTrue(TEXT("free"), Free->GetBoolField(TEXT("free")));
			TestFalse(TEXT("free: no zero price"), Free->HasField(TEXT("price")));

			const TSharedPtr<FJsonObject> Unpriced = (*Licenses)[3]->AsObject();
			TestFalse(TEXT("unpriced: not free"), Unpriced->GetBoolField(TEXT("free")));
			TestFalse(TEXT("unpriced: no price"), Unpriced->HasField(TEXT("price")));

			TestFalse(TEXT("no currency: no price"), (*Licenses)[4]->AsObject()->HasField(TEXT("price")));
			TestFalse(TEXT("no listing price"), Root->HasField(TEXT("startingPrice")));
		});

		It("gives the listing's fabUrl", [this]()
		{
			FFabListingDetail Detail;
			Detail.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			Detail.FabUrl = TEXT("https://www.fab.com/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			TestTrue(TEXT("fabUrl"), Root.IsValid()
				&& Root->GetStringField(TEXT("fabUrl")) == TEXT("https://www.fab.com/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b"));
		});

		It("states a limited-time free offer and when it ends, and nothing otherwise", [this]()
		{
			// The only thing that tells a caller this listing will not install, in any format,
			// until the user adds it to their library.
			FFabListingDetail Detail;
			Detail.Uid = TEXT("e57ff036-fb84-4c86-af7d-8c2a75965c73");

			const TSharedPtr<FJsonObject> Priced = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			if (!Priced)
			{
				AddError(TEXT("The listing detail was not readable JSON."));
				return;
			}

			TestFalse(TEXT("no flag without an offer"), Priced->HasField(TEXT("limitedTimeFree")));
			TestFalse(TEXT("no end without an offer"), Priced->HasField(TEXT("freeUntil")));

			Detail.bIsLimitedTimeFree = true;
			Detail.LimitedTimeFreeUntil = TEXT("2026-10-20T13:59:00Z");
			const TSharedPtr<FJsonObject> Limited = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			if (!Limited)
			{
				AddError(TEXT("The listing detail was not readable JSON."));
				return;
			}

			TestTrue(TEXT("flagged"), Limited->GetBoolField(TEXT("limitedTimeFree")));
			TestEqual(TEXT("ends"), Limited->GetStringField(TEXT("freeUntil")), TEXT("2026-10-20T13:59:00Z"));
			TestFalse(TEXT("not free for good"), Limited->GetBoolField(TEXT("free")));
		});

		It("reports the Unreal format's specs where the detail route gave them", [this]()
		{
			FFabCatalogAssetFormat Unreal;
			Unreal.Code = TEXT("unreal-engine");
			Unreal.EngineVersions = {TEXT("UE_5.4"), TEXT("UE_5.6")};
			Unreal.TargetPlatforms = {TEXT("Windows"), TEXT("Mac")};
			Unreal.DistributionMethod = TEXT("code_plugin");

			FFabCatalogAssetFormat Fbx;
			Fbx.Code = TEXT("fbx");

			FFabListingDetail Detail;
			Detail.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			Detail.AssetFormats = {Unreal, Fbx};
			Detail.AssetFormatCodes = {TEXT("unreal-engine"), TEXT("fbx")};

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
			if (!Root)
			{
				AddError(TEXT("The listing detail was not readable JSON."));
				return;
			}

			TArray<FString> Codes;
			TArray<FString> Versions;
			TArray<FString> Platforms;
			TestTrue(TEXT("codes"), Root->TryGetStringArrayField(TEXT("assetFormats"), Codes));
			TestEqual(TEXT("codes unchanged"), Codes, TArray<FString>{TEXT("unreal-engine"), TEXT("fbx")});
			TestTrue(TEXT("versions"), Root->TryGetStringArrayField(TEXT("engineVersions"), Versions));
			TestEqual(TEXT("versions as reported"), Versions, TArray<FString>{TEXT("UE_5.4"), TEXT("UE_5.6")});
			TestTrue(TEXT("platforms"), Root->TryGetStringArrayField(TEXT("targetPlatforms"), Platforms));
			TestEqual(TEXT("platforms as reported"), Platforms, TArray<FString>{TEXT("Windows"), TEXT("Mac")});
			TestEqual(TEXT("method"), Root->GetStringField(TEXT("distributionMethod")), TEXT("code_plugin"));
		});

		It("invents no specs where the detail route gave none", [this]()
		{
			// An older deployment, or a caller that fills only the codes: no field at all, so nothing reads
			// as "supports no engine version" or "no platform".
			FFabCatalogAssetFormat Unreal;
			Unreal.Code = TEXT("unreal-engine");

			FFabListingDetail Unreported;
			Unreported.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			Unreported.AssetFormats = {Unreal};
			Unreported.AssetFormatCodes = {TEXT("unreal-engine")};

			FFabListingDetail CodesOnly;
			CodesOnly.Uid = TEXT("9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b");
			CodesOnly.AssetFormatCodes = {TEXT("unreal-engine")};

			for (const FFabListingDetail& Detail : {Unreported, CodesOnly})
			{
				const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeListingDetail(Detail));
				if (!Root)
				{
					AddError(TEXT("The listing detail was not readable JSON."));
					return;
				}

				TestTrue(TEXT("codes kept"), Root->HasField(TEXT("assetFormats")));
				TestFalse(TEXT("no versions"), Root->HasField(TEXT("engineVersions")));
				TestFalse(TEXT("no platforms"), Root->HasField(TEXT("targetPlatforms")));
				TestFalse(TEXT("no method"), Root->HasField(TEXT("distributionMethod")));
			}
		});
	});

	Describe("Install results", [this]()
	{
		It("reports a started download rather than a finished install", [this]()
		{
			// The workflow reports nothing back once the download is handed over. A status of
			// "installed" would be relayed to the user as fact minutes before it is true.
			const TSharedPtr<FJsonObject> Root = ParseObject(
				FabToolsetJson::SerializeInstallStarted(
					TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125"), TEXT("unreal-engine"), TEXT("UE_5.6"), TEXT("Norway Maple"),
					FabToolsetJson::EFabInstallKind::Content));
			if (!Root)
			{
				AddError(TEXT("The install result was not readable JSON."));
				return;
			}

			TestEqual(TEXT("status"), Root->GetStringField(TEXT("status")), TEXT("handed-to-editor"));
			TestEqual(TEXT("listingId"), Root->GetStringField(TEXT("listingId")), TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125"));
			TestEqual(TEXT("assetFormat"), Root->GetStringField(TEXT("assetFormat")), TEXT("unreal-engine"));
			TestEqual(TEXT("engineVersion"), Root->GetStringField(TEXT("engineVersion")), TEXT("UE_5.6"));
			TestEqual(TEXT("title"), Root->GetStringField(TEXT("title")), TEXT("Norway Maple"));
			TestEqual(TEXT("kind"), Root->GetStringField(TEXT("kind")), TEXT("content"));
			TestTrue(TEXT("message says it is not ready"), Root->GetStringField(TEXT("message")).Contains(TEXT("not ready yet")));
			TestFalse(TEXT("no url field"), Root->HasField(TEXT("downloadUrl")));
		});

		It("omits the engine version for a format that has none", [this]()
		{
			const TSharedPtr<FJsonObject> Root = ParseObject(
				FabToolsetJson::SerializeInstallStarted(
					TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125"), TEXT("glb"), FString(), TEXT("Norway Maple"),
					FabToolsetJson::EFabInstallKind::Content));
			if (!Root)
			{
				AddError(TEXT("The install result was not readable JSON."));
				return;
			}

			TestEqual(TEXT("assetFormat"), Root->GetStringField(TEXT("assetFormat")), TEXT("glb"));
			TestFalse(TEXT("no engineVersion"), Root->HasField(TEXT("engineVersion")));
		});

		It("says a plugin install needs a restart", [this]()
		{
			// A plugin download finishes and then stops. Reported the same way as content, the
			// caller would tell the user to wait for something that never arrives.
			const TSharedPtr<FJsonObject> Root = ParseObject(
				FabToolsetJson::SerializeInstallStarted(
					TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125"), TEXT("unreal-engine"), TEXT("UE_5.6"), TEXT("Voxel Plugin"),
					FabToolsetJson::EFabInstallKind::Plugin));
			if (!Root)
			{
				AddError(TEXT("The install result was not readable JSON."));
				return;
			}

			TestEqual(TEXT("kind"), Root->GetStringField(TEXT("kind")), TEXT("plugin"));
			TestTrue(TEXT("message names the restart"),
				Root->GetStringField(TEXT("message")).Contains(TEXT("restart")));
			TestTrue(TEXT("message says it is not usable yet"),
				Root->GetStringField(TEXT("message")).Contains(TEXT("not usable yet")));
		});

		It("distinguishes an install that was already running", [this]()
		{
			// InstallAsset drops a duplicate with only a log line, so this case has to be visible
			// in the result. "The download has started" would describe a call that did nothing.
			const TSharedPtr<FJsonObject> Root = ParseObject(
				FabToolsetJson::SerializeInstallAlreadyRunning(
					TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125"), TEXT("gltf"), TEXT("Norway Maple")));
			if (!Root)
			{
				AddError(TEXT("The install result was not readable JSON."));
				return;
			}

			TestEqual(TEXT("status"), Root->GetStringField(TEXT("status")), TEXT("already-in-progress"));
			TestEqual(TEXT("assetFormat"), Root->GetStringField(TEXT("assetFormat")), TEXT("gltf"));
			TestTrue(TEXT("message says nothing was started"),
				Root->GetStringField(TEXT("message")).Contains(TEXT("Nothing new was started")));
		});

		It("hands a choice of files back without starting anything", [this]()
		{
			FFabResolvedDownload Low;
			Low.Kind = EFabDownloadKind::File;
			Low.ArtifactId = TEXT("3b1f0c9e2a8d4f6b9c7e1a2b3c4d5e6f");
			Low.FileName = TEXT("Rock_Low.glb");
			Low.DownloadUrl = TEXT("https://cdn.example/files/Rock_Low.glb?sig=1");

			FFabResolvedDownload High = Low;
			High.ArtifactId = TEXT("9a7e5d3c1b0f4e2d8c6a4b2e0f1d3c5a");
			High.FileName = TEXT("Rock_High.glb");
			High.DownloadUrl = TEXT("https://cdn.example/files/Rock_High.glb?sig=2");

			const FString Serialized = FabToolsetJson::SerializeChooseFile(
				TEXT("ac91908b-5c8b-4073-b4e0-d60c18798125"), TEXT("glb"), TEXT("Rock"), {Low, High});
			const TSharedPtr<FJsonObject> Root = ParseObject(Serialized);
			if (!Root)
			{
				AddError(TEXT("The choose-file result was not readable JSON."));
				return;
			}

			TestEqual(TEXT("status"), Root->GetStringField(TEXT("status")), TEXT("choose-file"));
			TestTrue(TEXT("message names the argument to pass back"),
				Root->GetStringField(TEXT("message")).Contains(TEXT("fileId")));

			const TArray<TSharedPtr<FJsonValue>>& Files = Root->GetArrayField(TEXT("files"));
			if (TestEqual(TEXT("both files"), Files.Num(), 2))
			{
				TestEqual(TEXT("fileId"), Files[1]->AsObject()->GetStringField(TEXT("fileId")), TEXT("9a7e5d3c1b0f4e2d8c6a4b2e0f1d3c5a"));
				TestEqual(TEXT("fileName"), Files[1]->AsObject()->GetStringField(TEXT("fileName")), TEXT("Rock_High.glb"));
			}

			// The urls are signed and expire in minutes; in a tool result they would outlive their use.
			TestFalse(TEXT("no signed url anywhere"), Serialized.Contains(TEXT("sig=")));
		});

		It("refuses a choice of files whose ids cannot be passed back", [this]()
		{
			// The choice is answered with a fileId. A file without one, with one install_fab_listing
			// rejects, or with the same one as another leaves the caller no answer that works.
			FFabResolvedDownload Low;
			Low.Kind = EFabDownloadKind::File;
			Low.ArtifactId = TEXT("3b1f0c9e2a8d4f6b9c7e1a2b3c4d5e6f");
			Low.FileName = TEXT("Rock_Low.glb");

			FFabResolvedDownload High = Low;
			High.ArtifactId = TEXT("9a7e5d3c1b0f4e2d8c6a4b2e0f1d3c5a");
			High.FileName = TEXT("Rock_High.glb");

			TestTrue(TEXT("distinct ids"), FabToolsetJson::HasDistinctFileIds({Low, High}));

			FFabResolvedDownload Unnamed = High;
			Unnamed.ArtifactId.Reset();
			TestFalse(TEXT("missing id"), FabToolsetJson::HasDistinctFileIds({Low, Unnamed}));

			FFabResolvedDownload Unsafe = High;
			Unsafe.ArtifactId = TEXT("files/high");
			TestFalse(TEXT("unsafe id"), FabToolsetJson::HasDistinctFileIds({Low, Unsafe}));

			// install_fab_listing matches a fileId without case, so these two are the same answer.
			FFabResolvedDownload Repeated = High;
			Repeated.ArtifactId = Low.ArtifactId.ToUpper();
			TestFalse(TEXT("same id in another case"), FabToolsetJson::HasDistinctFileIds({Low, Repeated}));
		});
	});

	Describe("Megascans routing", [this]()
	{
		It("routes by the listing's seller when detail answers and names it", [this]()
		{
			FFabListingDetail Detail;
			Detail.bIsQuixel = true;
			Detail.bHasSellerIdentity = true;

			bool bIsQuixel = false;
			FString Error;
			TestTrue(TEXT("installs"), FabToolsetJson::ResolveGltfArchiveRoute(true, Detail, FString(), TOptional<bool>(), bIsQuixel, Error));
			TestTrue(TEXT("megascans"), bIsQuixel);

			Detail.bIsQuixel = false;
			TestTrue(TEXT("installs too"), FabToolsetJson::ResolveGltfArchiveRoute(true, Detail, FString(), TOptional<bool>(), bIsQuixel, Error));
			TestFalse(TEXT("generic"), bIsQuixel);

			// Detail's own answer is the newer one, over anything remembered from a search - either way.
			Detail.bIsQuixel = true;
			TestTrue(TEXT("installs again"), FabToolsetJson::ResolveGltfArchiveRoute(true, Detail, FString(), TOptional<bool>(false), bIsQuixel, Error));
			TestTrue(TEXT("by detail"), bIsQuixel);

			Detail.bIsQuixel = false;
			TestTrue(TEXT("installs once more"), FabToolsetJson::ResolveGltfArchiveRoute(true, Detail, FString(), TOptional<bool>(true), bIsQuixel, Error));
			TestFalse(TEXT("by detail again"), bIsQuixel);
		});

		It("routes a detail that does not name the seller by what an earlier answer said, or not at all", [this]()
		{
			// A detail answer without a seller says nothing either way: it must not stand for "not Megascans",
			// nor overwrite an earlier answer that named the seller.
			FFabListingDetail Detail;
			Detail.bHasSellerIdentity = false;

			bool bIsQuixel = false;
			FString Error;
			TestTrue(TEXT("known Megascans installs"), FabToolsetJson::ResolveGltfArchiveRoute(true, Detail, FString(), TOptional<bool>(true), bIsQuixel, Error));
			TestTrue(TEXT("through the Megascans import"), bIsQuixel);
			TestTrue(TEXT("no error"), Error.IsEmpty());

			bIsQuixel = true;
			TestTrue(TEXT("known generic installs"), FabToolsetJson::ResolveGltfArchiveRoute(true, Detail, FString(), TOptional<bool>(false), bIsQuixel, Error));
			TestFalse(TEXT("through the generic import"), bIsQuixel);

			bIsQuixel = true;
			TestFalse(TEXT("unknown is not installed"), FabToolsetJson::ResolveGltfArchiveRoute(true, Detail, FString(), TOptional<bool>(), bIsQuixel, Error));
			TestFalse(TEXT("not routed"), bIsQuixel);
			TestTrue(TEXT("says nothing was installed"), Error.Contains(TEXT("Nothing was installed")));
			TestTrue(TEXT("says why"), Error.Contains(TEXT("do not name its seller")));
			TestTrue(TEXT("offers the library search"), Error.Contains(TEXT("search_fab_my_library")));
		});

		It("installs a listing detail does not show through the import an earlier answer from Fab named", [this]()
		{
			// A listing no longer public answers not found, and its owner can still download it; only an earlier
			// search or library answer from Fab says which import it needs.
			for (const EFabCatalogFailure Failure : {EFabCatalogFailure::NotFound, EFabCatalogFailure::MatureContentHidden})
			{
				FFabListingDetail Failed;
				Failed.Failure = Failure;

				bool bIsQuixel = false;
				FString Error;
				TestTrue(TEXT("megascans installs"), FabToolsetJson::ResolveGltfArchiveRoute(
					false, Failed, TEXT("Fab has no such listing."), TOptional<bool>(true), bIsQuixel, Error));
				TestTrue(TEXT("through the Megascans import"), bIsQuixel);
				TestTrue(TEXT("no error"), Error.IsEmpty());

				bIsQuixel = true;
				TestTrue(TEXT("generic installs"), FabToolsetJson::ResolveGltfArchiveRoute(
					false, Failed, TEXT("Fab has no such listing."), TOptional<bool>(false), bIsQuixel, Error));
				TestFalse(TEXT("through the generic import"), bIsQuixel);
				TestTrue(TEXT("no error either"), Error.IsEmpty());
			}
		});

		It("fails a listing detail does not show when no earlier answer from Fab named it, rather than guessing", [this]()
		{
			// A 404 alone says nothing about the seller: either import could be the wrong one.
			for (const EFabCatalogFailure Failure : {EFabCatalogFailure::NotFound, EFabCatalogFailure::MatureContentHidden})
			{
				FFabListingDetail Failed;
				Failed.Failure = Failure;

				bool bIsQuixel = true;
				FString Error;
				TestFalse(TEXT("not installed"), FabToolsetJson::ResolveGltfArchiveRoute(
					false, Failed, TEXT("Fab has no such listing."), TOptional<bool>(), bIsQuixel, Error));
				TestFalse(TEXT("not routed"), bIsQuixel);
				TestTrue(TEXT("says nothing was installed"), Error.Contains(TEXT("Nothing was installed")));
				TestTrue(TEXT("says why"), Error.Contains(TEXT("whether it is Quixel Megascans content")));
				TestTrue(TEXT("offers the library search"), Error.Contains(TEXT("search_fab_my_library")));
				TestTrue(TEXT("offers the Fab tab"), Error.Contains(TEXT("Fab tab")));
			}
		});

		It("fails, and says so on its own, when Fab has switched listing details off", [this]()
		{
			// Not a missing listing, and not a reason to guess: a Megascans archive would import untextured.
			FFabListingDetail Failed;
			Failed.Failure = EFabCatalogFailure::EndpointDisabled;

			// Whatever an earlier answer said: only a refusal of the listing itself falls back on it.
			for (const TOptional<bool>& KnownQuixel : {TOptional<bool>(), TOptional<bool>(true), TOptional<bool>(false)})
			{
				bool bIsQuixel = true;
				FString Error;
				TestFalse(TEXT("not installed"), FabToolsetJson::ResolveGltfArchiveRoute(
					false, Failed, TEXT("This Fab tool is not available now."), KnownQuixel, bIsQuixel, Error));
				TestFalse(TEXT("not routed"), bIsQuixel);
				TestTrue(TEXT("says nothing was installed"), Error.Contains(TEXT("Nothing was installed")));
				TestTrue(TEXT("names the switched-off route"), Error.Contains(TEXT("switched off listing details")));
				TestTrue(TEXT("says not to retry"), Error.Contains(TEXT("do not retry")));
				TestTrue(TEXT("offers the way on"), Error.Contains(TEXT("Fab tab")));
			}
		});

		It("fails, rather than guessing, when the lookup itself failed", [this]()
		{
			FFabListingDetail Failed;
			Failed.Failure = EFabCatalogFailure::Other;

			for (const TOptional<bool>& KnownQuixel : {TOptional<bool>(), TOptional<bool>(true), TOptional<bool>(false)})
			{
				bool bIsQuixel = true;
				FString Error;
				TestFalse(TEXT("not installed"), FabToolsetJson::ResolveGltfArchiveRoute(
					false, Failed, TEXT("Could not reach Fab. Check your network connection."), KnownQuixel, bIsQuixel, Error));
				TestFalse(TEXT("not routed"), bIsQuixel);
				TestTrue(TEXT("passes the cause on"), Error.Contains(TEXT("Could not reach Fab")));
				TestFalse(TEXT("not called switched off"), Error.Contains(TEXT("switched off")));

				TestFalse(TEXT("no cause given"), FabToolsetJson::ResolveGltfArchiveRoute(false, Failed, FString(), KnownQuixel, bIsQuixel, Error));
				TestTrue(TEXT("says to retry"), Error.Contains(TEXT("Try again shortly")));
			}
		});
	});

	Describe("Seller search", [this]()
	{
		It("gives each seller's id and name, and leaves out what Fab did not report", [this]()
		{
			FFabSeller Seller;
			Seller.SellerId = TEXT("s-1");
			Seller.SellerName = TEXT("StoneForge");

			FFabSellerPage Page;
			Page.Sellers.Add(Seller);

			const TSharedPtr<FJsonObject> Result = FirstResultOf(FabToolsetJson::SerializeSellerPage(TEXT("stone"), Page));
			if (!Result)
			{
				return;
			}

			TestEqual(TEXT("sellerId"), Result->GetStringField(TEXT("sellerId")), TEXT("s-1"));
			TestEqual(TEXT("sellerName"), Result->GetStringField(TEXT("sellerName")), TEXT("StoneForge"));
			TestFalse(TEXT("no empty profileUrl"), Result->HasField(TEXT("profileUrl")));
			TestFalse(TEXT("no empty traderStatus"), Result->HasField(TEXT("traderStatus")));

			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeSellerPage(TEXT("stone"), Page));
			TestFalse(TEXT("no cursor on the last page"), Root && Root->HasField(TEXT("nextCursor")));
		});

		It("rejects a name Fab would refuse before sending anything", [this]()
		{
			// These run ahead of the module lookup, so none starts a request.
			for (const TCHAR* Name : {TEXT(""), TEXT("ab"), TEXT("  ab  ")})
			{
				const TStrongObjectPtr<UAsyncFunctionResultString> Result(UFabToolset::SearchFabSellers(Name));
				TestTrue(FString::Printf(TEXT("'%s' rejected"), Name), Result.IsValid() && Result->Error.Contains(TEXT("3 to 250 characters")));
			}

			const TStrongObjectPtr<UAsyncFunctionResultString> TooLong(UFabToolset::SearchFabSellers(FString::ChrN(251, TEXT('a'))));
			TestTrue(TEXT("251 characters rejected"), TooLong.IsValid() && TooLong->Error.Contains(TEXT("3 to 250 characters")));
		});
	});

	Describe("Sign-in results", [this]()
	{
		It("reports an opened browser rather than a signed-in user", [this]()
		{
			// Sign-in finishes outside the editor and cannot be confirmed from here.
			const TSharedPtr<FJsonObject> Root = ParseObject(FabToolsetJson::SerializeSignInStarted());
			if (!Root)
			{
				AddError(TEXT("The sign-in result was not readable JSON."));
				return;
			}

			TestEqual(TEXT("status"), Root->GetStringField(TEXT("status")), TEXT("browser-opened"));
			TestTrue(TEXT("message names the follow-up call"),
				Root->GetStringField(TEXT("message")).Contains(TEXT("search_fab_my_library")));
		});
	});

	Describe("Tool guidance", [this]()
	{
		const auto ToolTipOf = [this](FName FunctionName)
		{
			const UFunction* const Function = UFabToolset::StaticClass()->FindFunctionByName(FunctionName);
			TestNotNull(*FunctionName.ToString(), Function);
			return Function ? Function->GetMetaData(TEXT("ToolTip")) : FString();
		};

		It("gives library results a fabUrl to copy rather than sending the agent to listing details for one", [this, ToolTipOf]()
		{
			const FString ToolTip = ToolTipOf(GET_FUNCTION_NAME_CHECKED(UFabToolset, SearchFabMyLibrary));
			TestTrue(TEXT("fabUrl named"), ToolTip.Contains(TEXT("fabUrl is the listing's page on Fab")));
			TestFalse(TEXT("old advice gone"), ToolTip.Contains(TEXT("These results carry no fabUrl")));
		});

		It("no longer says listing details can never report engine versions", [this, ToolTipOf]()
		{
			const FString ToolTip = ToolTipOf(GET_FUNCTION_NAME_CHECKED(UFabToolset, GetFabListingDetails));
			TestFalse(TEXT("old claim gone"), ToolTip.Contains(TEXT("It does NOT report supported engine versions")));
			TestTrue(TEXT("when reported"), ToolTip.Contains(TEXT("appear only when Fab reports them")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
