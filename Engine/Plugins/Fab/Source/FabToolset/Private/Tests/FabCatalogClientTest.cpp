// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FabCatalogClient.h"
#include "FabCatalogParser.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const auto CatalogClientTestFlags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;

	/** An error body with this detail, as Fab sends one. */
	FString DetailBody(const FString& Detail)
	{
		return FString::Printf(TEXT(R"JSON({"detail":"%ls"})JSON"), *Detail);
	}

	const FString EndpointDisabledBody = TEXT(R"JSON({"detail":"This endpoint is currently disabled.","code":"endpoint_disabled"})JSON");
}

BEGIN_DEFINE_SPEC(FFabCatalogClientSpec, "FabToolset.CatalogClient", CatalogClientTestFlags)
END_DEFINE_SPEC(FFabCatalogClientSpec)

void FFabCatalogClientSpec::Define()
{
	Describe("Failure kinds", [this]()
	{
		It("tells a switched-off route from every other failure, by its code", [this]()
		{
			TestTrue(TEXT("switched off"), FFabCatalogClient::ClassifyFailure(403, EndpointDisabledBody) == EFabCatalogFailure::EndpointDisabled);

			// The same detail without the code is not one, and neither is the code under another status.
			TestTrue(TEXT("no code"),
				FFabCatalogClient::ClassifyFailure(403, DetailBody(TEXT("This endpoint is currently disabled."))) == EFabCatalogFailure::Other);
		});

		It("reads a missing listing and hidden mature content as refusals of the listing itself", [this]()
		{
			TestTrue(TEXT("not found"), FFabCatalogClient::ClassifyFailure(404, DetailBody(TEXT("Not found."))) == EFabCatalogFailure::NotFound);
			TestTrue(TEXT("mature"),
				FFabCatalogClient::ClassifyFailure(403, DetailBody(TEXT("Mature content hidden for user"))) == EFabCatalogFailure::MatureContentHidden);
		});

		It("reads everything else as a failure that says nothing about the listing", [this]()
		{
			TestTrue(TEXT("no answer"), FFabCatalogClient::ClassifyFailure(0, FString()) == EFabCatalogFailure::Other);
			TestTrue(TEXT("server error"), FFabCatalogClient::ClassifyFailure(500, FString()) == EFabCatalogFailure::Other);
			TestTrue(TEXT("throttled"), FFabCatalogClient::ClassifyFailure(429, FString()) == EFabCatalogFailure::Other);
			TestTrue(TEXT("token refused"), FFabCatalogClient::ClassifyFailure(401, FString()) == EFabCatalogFailure::Other);
			TestTrue(TEXT("another 403"), FFabCatalogClient::ClassifyFailure(403, DetailBody(TEXT("Forbidden"))) == EFabCatalogFailure::Other);
		});
	});

	Describe("Known Megascans listings", [this]()
	{
		const FString ProdHost = TEXT("https://www.fab.com");
		const FString GamedevHost = TEXT("https://agents.gamedev.example");
		const FString MegascansUid = TEXT("2b6a1c3d-4e5f-4a7b-8c9d-0e1f2a3b4c5d");
		const FString GenericUid = TEXT("7f8e9d0c-1b2a-4c3d-9e8f-7a6b5c4d3e2f");

		It("remembers what an answer from one API host said, for that host only", [this, ProdHost, GamedevHost, MegascansUid, GenericUid]()
		{
			const TSharedRef<FFabCatalogClient> Client = MakeShared<FFabCatalogClient>();

			TestFalse(TEXT("nothing known yet"), Client->FindKnownQuixelListing(ProdHost, MegascansUid).IsSet());

			Client->RememberQuixelListing(ProdHost, MegascansUid, true);
			Client->RememberQuixelListing(ProdHost, GenericUid, false);

			const TOptional<bool> Megascans = Client->FindKnownQuixelListing(ProdHost, MegascansUid);
			TestTrue(TEXT("megascans known"), Megascans.IsSet() && Megascans.GetValue());

			const TOptional<bool> Generic = Client->FindKnownQuixelListing(ProdHost, GenericUid);
			TestTrue(TEXT("generic known"), Generic.IsSet() && !Generic.GetValue());

			// Another environment's backend has its own listings, and its own answers.
			TestFalse(TEXT("not for another host"), Client->FindKnownQuixelListing(GamedevHost, MegascansUid).IsSet());
			TestFalse(TEXT("nor for no host"), Client->FindKnownQuixelListing(FString(), MegascansUid).IsSet());
			TestFalse(TEXT("nor for no listing"), Client->FindKnownQuixelListing(ProdHost, FString()).IsSet());
		});

		It("remembers every listing a search or library page names, and the newest answer for each", [this, ProdHost, MegascansUid, GenericUid]()
		{
			const TSharedRef<FFabCatalogClient> Client = MakeShared<FFabCatalogClient>();

			FFabCatalogListing Megascans;
			Megascans.Uid = MegascansUid;
			Megascans.bIsQuixel = true;
			Megascans.bHasSellerIdentity = true;
			FFabCatalogPage CatalogPage;
			CatalogPage.Listings.Add(Megascans);
			Client->RememberQuixelListings(ProdHost, CatalogPage);

			FFabOwnedListing Generic;
			Generic.ListingUid = GenericUid;
			Generic.bIsQuixel = false;
			Generic.bHasSellerIdentity = true;
			FFabOwnedListingPage LibraryPage;
			LibraryPage.Listings.Add(Generic);
			Client->RememberQuixelListings(ProdHost, LibraryPage);

			TestTrue(TEXT("from the catalog page"), Client->FindKnownQuixelListing(ProdHost, MegascansUid).Get(false));
			const TOptional<bool> FromLibrary = Client->FindKnownQuixelListing(ProdHost, GenericUid);
			TestTrue(TEXT("from the library page"), FromLibrary.IsSet() && !FromLibrary.GetValue());

			Client->RememberQuixelListing(ProdHost, MegascansUid, false);
			const TOptional<bool> Newest = Client->FindKnownQuixelListing(ProdHost, MegascansUid);
			TestTrue(TEXT("the newest answer"), Newest.IsSet() && !Newest.GetValue());
		});

		It("starts over only for a listing it has no room for", [this, ProdHost, MegascansUid]()
		{
			const TSharedRef<FFabCatalogClient> Client = MakeShared<FFabCatalogClient>();

			// Filled to MaxKnownQuixelListings, 4096 in FabCatalogClient.cpp.
			Client->RememberQuixelListing(ProdHost, MegascansUid, true);
			for (int32 Index = 1; Index < 4096; ++Index)
			{
				Client->RememberQuixelListing(ProdHost, FString::Printf(TEXT("listing-%d"), Index), false);
			}

			Client->RememberQuixelListing(ProdHost, TEXT("listing-1"), true);
			TestTrue(TEXT("kept on an update"), Client->FindKnownQuixelListing(ProdHost, MegascansUid).Get(false));

			Client->RememberQuixelListing(ProdHost, TEXT("listing-4096"), false);
			TestFalse(TEXT("started over for a new one"), Client->FindKnownQuixelListing(ProdHost, MegascansUid).IsSet());
		});

		It("keeps the whole of a page it starts over for", [this, ProdHost]()
		{
			const TSharedRef<FFabCatalogClient> Client = MakeShared<FFabCatalogClient>();

			// Six short of MaxKnownQuixelListings, so a page of seven does not fit.
			for (int32 Index = 0; Index < 4090; ++Index)
			{
				Client->RememberQuixelListing(ProdHost, FString::Printf(TEXT("listing-%d"), Index), false);
			}

			FFabCatalogPage Page;
			for (int32 Index = 0; Index < 7; ++Index)
			{
				FFabCatalogListing& Listing = Page.Listings.AddDefaulted_GetRef();
				Listing.Uid = FString::Printf(TEXT("page-%d"), Index);
				Listing.bIsQuixel = true;
				Listing.bHasSellerIdentity = true;
			}

			Client->RememberQuixelListings(ProdHost, Page);
			TestTrue(TEXT("first of the page kept"), Client->FindKnownQuixelListing(ProdHost, TEXT("page-0")).Get(false));
			TestTrue(TEXT("last of the page kept"), Client->FindKnownQuixelListing(ProdHost, TEXT("page-6")).Get(false));
		});

		It("records nothing for an answer that does not name the seller, and keeps what an earlier one said", [this, ProdHost, MegascansUid, GenericUid]()
		{
			// Parsed as Fab sends them: the seller null, missing, or without a uid says nothing about it.
			const TSharedRef<FFabCatalogClient> Client = MakeShared<FFabCatalogClient>();

			FFabCatalogPage KnownPage;
			FString ParseError;
			TestTrue(TEXT("known page parsed"), FabCatalogParser::ParseSearchPage(FString::Printf(TEXT(R"JSON({ "results": [
				{ "uid": "%s", "user": { "uid": "45ea3429-f62c-4f17-aa15-5bb9dfcd0079" } }
			] })JSON"), *MegascansUid), KnownPage, ParseError));
			Client->RememberQuixelListings(ProdHost, KnownPage);

			FFabCatalogPage SilentPage;
			TestTrue(TEXT("silent page parsed"), FabCatalogParser::ParseSearchPage(FString::Printf(TEXT(R"JSON({ "results": [
				{ "uid": "%s", "user": null },
				{ "uid": "%s" }
			] })JSON"), *MegascansUid, *GenericUid), SilentPage, ParseError));
			Client->RememberQuixelListings(ProdHost, SilentPage);

			FFabOwnedListingPage SilentLibrary;
			TestTrue(TEXT("silent library parsed"), FabCatalogParser::ParseOwnedListingPage(FString::Printf(TEXT(R"JSON({ "results": [
				{ "listing": { "uid": "%s", "publisher": { "sellerName": "Quixel Megascans" } } },
				{ "listing": { "uid": "%s", "publisher": { "uid": null } } }
			] })JSON"), *MegascansUid, *GenericUid), SilentLibrary, ParseError));
			Client->RememberQuixelListings(ProdHost, SilentLibrary);

			const TOptional<bool> Kept = Client->FindKnownQuixelListing(ProdHost, MegascansUid);
			TestTrue(TEXT("the earlier answer kept"), Kept.IsSet() && Kept.GetValue());
			TestFalse(TEXT("nothing recorded for a listing never named"), Client->FindKnownQuixelListing(ProdHost, GenericUid).IsSet());
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
