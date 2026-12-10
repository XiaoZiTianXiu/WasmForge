// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabCatalogClient.h"

#include "FabCatalogParser.h"
#include "FabModule.h"

#include "GenericPlatform/GenericPlatformHttp.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"

DEFINE_LOG_CATEGORY_STATIC(LogFabToolset, Log, All);

namespace
{
	/** The client FFabCatalogClient::Get returns, between FabToolset's startup and shutdown. */
	TSharedPtr<FFabCatalogClient> SharedClient;

	const FString FabShutDownMessage = TEXT("Fab was shut down before the request completed.");

	const FString CatalogSearchPath = TEXT("/p/agents/listings/search");
	const FString ListingDetailPath = TEXT("/p/agents/listings/");
	const FString DownloadInfoPathSuffix = TEXT("/download-info");
	const FString LibrarySearchPath = TEXT("/p/agents/library/search");
	const FString SellerSearchPath = TEXT("/p/agents/sellers/search");

	/**
	 * Results per page, and the cap the routes enforce on it.
	 *
	 * The routes clamp a larger count to the cap without saying so. Clamped here as well, so the
	 * count this client sends is the count it will get.
	 */
	constexpr int32 DefaultResultCount = 24;
	constexpr int32 MaxResultCount = 24;

	/** The free-text limit the search route enforces. Longer queries are rejected. */
	constexpr int32 MaxQueryLength = 500;

	/** The asset format a catalog search defaults to when the caller names none. See FFabCatalogSearchFilter. */
	const FString UnrealAssetFormat = TEXT("unreal-engine");

	const FString NotSignedInMessage = TEXT("Not signed in to Fab. Use fab_sign_in to sign in, then try again.");

	const FString NotReachableMessage = TEXT("Could not reach Fab. Check your network connection.");

	const FString SignInUnavailableMessage = TEXT("Fab sign-in is not available in this editor, so your Fab library, listing details and downloads cannot be reached from here.");

	const FString InsecureHostMessage = TEXT("The Fab address in Fab settings is not https, so your Epic sign-in is not sent to it. Use an https address, or set a custom auth token for that backend.");

	const FString NotAListingUidMessage = TEXT("That is not a Fab listing uid.");

	// Fab switched the route off on purpose, so a retry gets the same answer. Each route is switched on its
	// own, so the message is about this tool alone.
	const FString EndpointDisabledMessage = TEXT(
		"This Fab tool is not available now. Tell the user, and do not call this tool again in this conversation. "
		"The other Fab tools are switched on separately and may still work.");

	// Fab refuses a signed-in account only when its age rating restriction applies, which no Fab setting lifts.
	const FString MatureRestrictedMessage = TEXT(
		"This listing is mature (18+) content, and this account's age rating does not allow it. Tell the user it is "
		"not available to their account. Do not retry, and do not suggest changing a Fab setting.");

	const FString MatureSignedOutMessage = TEXT(
		"This listing is mature (18+) content, and Fab shows its details only to a signed-in account. Use fab_sign_in "
		"to sign in, then try again, or ask the user to open the listing on fab.com.");

	/** How many listings FFabCatalogClient::KnownQuixelListings holds before it starts over. */
	constexpr int32 MaxKnownQuixelListings = 4096;

	/** The KnownQuixelListings key for a listing as one API host reported it. */
	FString MakeKnownListingKey(const FString& ApiHost, const FString& ListingUid)
	{
		return ApiHost + TEXT("|") + ListingUid;
	}

	/**
	 * Starts KnownQuixelListings over before a page that might not fit, so that starting over partway
	 * through cannot drop what the same page has just recorded.
	 */
	void MakeRoomForPage(TMap<FString, bool>& KnownQuixelListings, int32 PageListingCount)
	{
		if (KnownQuixelListings.Num() + PageListingCount > MaxKnownQuixelListings)
		{
			KnownQuixelListings.Reset();
		}
	}

	/**
	 * Whether a listing uid is "." or "..".
	 *
	 * UrlEncode escapes a slash but leaves '.' alone, since it is unreserved - so these two would
	 * reach the url path as dot segments, which the HTTP layer resolves to a different route.
	 */
	bool IsDotSegment(const FString& ListingUid)
	{
		return ListingUid == TEXT(".") || ListingUid == TEXT("..");
	}

	/**
	 * How long one request may take before it is abandoned.
	 *
	 * Without a deadline a connection that stalls after the headers never completes, so the
	 * completion delegate never runs and the caller waits for the rest of the editor session.
	 */
	constexpr float RequestTimeoutSeconds = 30.0f;

	/** Accumulates url-encoded query parameters, skipping any whose value is empty. */
	class FQueryStringBuilder
	{
	public:
		void Add(const FString& Key, const FString& Value)
		{
			if (Value.IsEmpty())
			{
				return;
			}

			Query += Query.IsEmpty() ? TEXT("?") : TEXT("&");
			Query += FGenericPlatformHttp::UrlEncode(Key);
			Query += TEXT("=");
			Query += FGenericPlatformHttp::UrlEncode(Value);
		}

		void Add(const FString& Key, int32 Value)
		{
			Add(Key, FString::FromInt(Value));
		}

		/** Comma-separated in one parameter: the routes' multiple-choice fields split a single value on commas and strip each part. */
		void Add(const FString& Key, const TArray<FString>& Values)
		{
			Add(Key, FString::Join(Values, TEXT(",")));
		}

		/** Adds a flag only when it is set: these filters narrow when false, they do not widen. */
		void AddIfSet(const FString& Key, bool bValue)
		{
			if (bValue)
			{
				Add(Key, TEXT("true"));
			}
		}

		const FString& ToString() const { return Query; }

	private:
		FString Query;
	};

	/** Clamps a caller's requested count into what the route will accept. */
	int32 ResolveResultCount(int32 Requested)
	{
		if (Requested <= 0)
		{
			return DefaultResultCount;
		}

		return FMath::Min(Requested, MaxResultCount);
	}

	/**
	 * A failure message followed by the server's own, when the body carries one.
	 *
	 * For a 404 the server's message is the only thing that separates the feature gate from a
	 * genuine miss, so it is passed on rather than replaced.
	 */
	FString AppendServerDetail(const FString& Message, const FString& Detail)
	{
		return Detail.IsEmpty() ? Message : FString::Printf(TEXT("%ls Fab says: %ls"), *Message, *Detail);
	}

	/**
	 * The failure message for a listing Fab does not offer in the caller's region.
	 *
	 * Fab's detail is quoted last: the newer refusal ends with the listing's Fab link, and nothing should
	 * follow a link the agent is to copy.
	 */
	FString DescribeRegionRefusal(const FString& Detail)
	{
		return FString::Printf(
			TEXT("Fab does not offer this listing in the user's region, so do not retry. Tell the user, and give them "
				 "the listing's Fab page, where they may be able to get it. Fab's reason: %ls"),
			*Detail);
	}

	/**
	 * The failure message for a download-info response, where the generic one would mislead.
	 *
	 * The generic 400 names search filters, and the generic 403 names no cause - but a signed-in
	 * user who does not own the listing is the likelier cause of a 403 here, and saying so tells the
	 * caller what would fix it. A 403 naming an EULA the account has not accepted is quoted instead,
	 * since it says which EULA and links it, and one naming the user's region is described, since
	 * neither is about ownership. Falls back to Error for everything else.
	 */
	FString DescribeDownloadInfoFailure(int32 StatusCode, const FString& Body, const FString& Error)
	{
		switch (StatusCode)
		{
		case 400:
		{
			const FString Detail = FabCatalogParser::ParseErrorDetail(Body);
			return Detail.IsEmpty()
				? TEXT("Fab rejected the download request.")
				: FString::Printf(TEXT("Fab rejected the download request: %ls"), *Detail);
		}

		case 403:
		{
			if (FabCatalogParser::IsEndpointDisabled(Body))
			{
				return EndpointDisabledMessage;
			}

			// Fab checks the signed-in account's own acceptance, so nothing here can accept it for the user.
			const FString Eula = FabCatalogParser::ParseEulaRefusal(Body);
			if (!Eula.IsEmpty())
			{
				return FString::Printf(TEXT("%ls This cannot be accepted from here: to accept it, open the Fab plugin in the editor and choose Add to library or Download on any item, then try the install again."), *Eula);
			}

			const FString Region = FabCatalogParser::ParseRegionRefusal(Body);
			if (!Region.IsEmpty())
			{
				return DescribeRegionRefusal(Region);
			}

			return TEXT("You don't appear to own a license to this listing, or it cannot be downloaded in that format.");
		}

		case 404:
			// Every reading is offered because the status carries none of them apart: a format or
			// engine version the listing does not offer, an entitlement the account lacks, and the
			// feature gate all answer 404.
			return AppendServerDetail(
				TEXT("Fab has no such download. The listing may not offer that format or engine version, "
					"you may not own the license to it, or this account may not have the agents API enabled."),
				FabCatalogParser::ParseErrorDetail(Body));

		default:
			return Error;
		}
	}
}

EFabCatalogFailure FFabCatalogClient::ClassifyFailure(int32 StatusCode, const FString& Body)
{
	if (StatusCode == 403 && FabCatalogParser::IsEndpointDisabled(Body))
	{
		return EFabCatalogFailure::EndpointDisabled;
	}

	if (StatusCode == 403 && FabCatalogParser::IsMatureContentRefusal(Body))
	{
		return EFabCatalogFailure::MatureContentHidden;
	}

	if (StatusCode == 404)
	{
		return EFabCatalogFailure::NotFound;
	}

	return EFabCatalogFailure::Other;
}

TOptional<bool> FFabCatalogClient::FindKnownQuixelListing(const FString& ListingUid) const
{
	return FindKnownQuixelListing(GetApiHost(), ListingUid);
}

TOptional<bool> FFabCatalogClient::FindKnownQuixelListing(const FString& ApiHost, const FString& ListingUid) const
{
	if (ApiHost.IsEmpty() || ListingUid.IsEmpty())
	{
		return {};
	}

	if (const bool* bIsQuixel = KnownQuixelListings.Find(MakeKnownListingKey(ApiHost, ListingUid)))
	{
		return *bIsQuixel;
	}

	return {};
}

void FFabCatalogClient::RememberQuixelListing(const FString& ApiHost, const FString& ListingUid, bool bIsQuixel)
{
	if (ApiHost.IsEmpty() || ListingUid.IsEmpty())
	{
		return;
	}

	FString Key = MakeKnownListingKey(ApiHost, ListingUid);
	if (KnownQuixelListings.Num() >= MaxKnownQuixelListings && !KnownQuixelListings.Contains(Key))
	{
		KnownQuixelListings.Reset();
	}

	KnownQuixelListings.Add(MoveTemp(Key), bIsQuixel);
}

void FFabCatalogClient::RememberQuixelListings(const FString& ApiHost, const FFabCatalogPage& Page)
{
	MakeRoomForPage(KnownQuixelListings, Page.Listings.Num());

	for (const FFabCatalogListing& Listing : Page.Listings)
	{
		// An answer that does not name the seller says nothing, and must not overwrite one that did.
		if (Listing.bHasSellerIdentity)
		{
			RememberQuixelListing(ApiHost, Listing.Uid, Listing.bIsQuixel);
		}
	}
}

void FFabCatalogClient::RememberQuixelListings(const FString& ApiHost, const FFabOwnedListingPage& Page)
{
	MakeRoomForPage(KnownQuixelListings, Page.Listings.Num());

	for (const FFabOwnedListing& Owned : Page.Listings)
	{
		if (Owned.bHasSellerIdentity)
		{
			RememberQuixelListing(ApiHost, Owned.ListingUid, Owned.bIsQuixel);
		}
	}
}

FFabCatalogClient* FFabCatalogClient::Get()
{
	return SharedClient.Get();
}

void FFabCatalogClient::Startup()
{
	SharedClient = MakeShared<FFabCatalogClient>();
}

void FFabCatalogClient::Shutdown()
{
	// The last reference, so this cancels every request still in flight, unanswered.
	SharedClient.Reset();
}

FFabCatalogClient::~FFabCatalogClient()
{
	// Unbound first: a cancelled request still completes, and nothing may answer a caller now.
	for (const TSharedRef<IHttpRequest>& Request : InFlightRequests)
	{
		Request->OnProcessRequestComplete().Unbind();
		Request->CancelRequest();
	}
}

FString FFabCatalogClient::GetApiHost()
{
	const IFabModule* const FabModule = IFabModule::GetPtr();
	return FabModule ? FabModule->GetAgentsApiHost() : FString();
}

FString FFabCatalogClient::GetPlatformName()
{
#if PLATFORM_WINDOWS
	return TEXT("Windows");
#elif PLATFORM_MAC
	return TEXT("Mac");
#elif PLATFORM_LINUX
	return TEXT("Linux");
#else
	return TEXT("Windows");
#endif
}

FString FFabCatalogClient::DescribeFailure(int32 StatusCode, const FString& Body, bool bWasAuthenticated)
{
	const FString Detail = FabCatalogParser::ParseErrorDetail(Body);

	switch (StatusCode)
	{
	case 400:
		// Worth quoting verbatim. Every filter these routes validate server-side - engine versions
		// most of all - fails this way, and the field that was rejected is named only in the body.
		return Detail.IsEmpty()
			? TEXT("Fab rejected the search filters.")
			: FString::Printf(TEXT("Fab rejected the search filters: %ls"), *Detail);

	case 401:
		// Only an anonymous request is helped by signing in. One that sent a bearer has already
		// been retried, and sign-in would hand back the same token - telling the caller to sign in
		// would send it round the same loop.
		return bWasAuthenticated
			? TEXT("Fab did not accept the sign-in token. Try again shortly, or check the custom auth token in Fab settings if one is set.")
			: NotSignedInMessage;

	case 403:
		// Ahead of the generic reading: Fab gives anonymous and signed-in callers the same body.
		if (FabCatalogParser::IsEndpointDisabled(Body))
		{
			return EndpointDisabledMessage;
		}

		if (FabCatalogParser::IsMatureContentRefusal(Body))
		{
			return bWasAuthenticated ? MatureRestrictedMessage : MatureSignedOutMessage;
		}

		// Ahead of the generic reading too: Fab may refuse a signed-out caller for its region, and that
		// refusal has a remedy of its own.
		if (!FabCatalogParser::ParseRegionRefusal(Body).IsEmpty())
		{
			return DescribeRegionRefusal(Detail);
		}

		// Refused, not unauthenticated: a signed-in account without access, or a proxy in front of
		// Fab. Signing in again changes neither.
		return Detail.IsEmpty()
			? TEXT("Fab refused the request (HTTP 403).")
			: FString::Printf(TEXT("Fab refused the request (HTTP 403): %ls"), *Detail);

	case 404:
		// The gate and a genuine miss are the same status here, so both readings are offered
		// rather than one being asserted. Only the authenticated case mentions the flag: an
		// anonymous caller has no flags, so naming one would be a false lead.
		return AppendServerDetail(
			bWasAuthenticated
				? TEXT("Fab has no such listing, or this account does not have the agents API enabled.")
				: TEXT("Fab has no such listing, or it is not publicly visible."),
			Detail);

	case 429:
		return TEXT("Too many requests to Fab. Wait a moment and try again.");

	default:
		if (StatusCode >= 500)
		{
			return TEXT("Fab is not responding correctly. Try again shortly.");
		}

		return FString::Printf(TEXT("Fab returned an unexpected response (HTTP %d)."), StatusCode);
	}
}

void FFabCatalogClient::SendRequest(const FString& Url, bool bRequireAuth, FResponseHandler OnDone, ERequestAttempt Attempt)
{
	const IFabModule* const FabModule = IFabModule::GetPtr();
	if (!FabModule)
	{
		OnDone(false, FString(), 0, FabShutDownMessage);
		return;
	}

	// Url was built for the environment current when the call began, and a sign-in wait or a 401
	// retry can come after a switch. The token read below belongs to the new environment, so it must
	// not go to the old host.
	if (!Url.StartsWith(FabModule->GetAgentsApiHost() + TEXT("/")))
	{
		OnDone(false, FString(), 0, TEXT("The Fab environment changed while this request was in progress. Try again."));
		return;
	}

	const FString Token = Attempt == ERequestAttempt::RetryAnonymous
		? FString()
		: FabModule->GetAuthTokenForUrl(Url);

	// A host the token may not go to was refused by the sign-in already, so no token here means none.
	if (Token.IsEmpty() && bRequireAuth)
	{
		OnDone(false, FString(), 0, NotSignedInMessage);
		return;
	}

	const bool bAuthenticated = !Token.IsEmpty();

	const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->SetVerb(TEXT("GET"));
	Request->SetURL(Url);
	Request->SetTimeout(RequestTimeoutSeconds);
	Request->SetHeader(TEXT("accept"), TEXT("application/json"));

	if (bAuthenticated)
	{
		Request->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %ls"), *Token));
	}

	const TWeakPtr<FFabCatalogClient> WeakThis = AsWeak();

	UE_LOGF(LogFabToolset, Verbose, "Fab catalog request: GET %ls (%ls)%ls",
		*Url,
		bAuthenticated ? TEXT("authenticated") : TEXT("anonymous"),
		Attempt == ERequestAttempt::First ? TEXT("") : TEXT(" (retry)"));

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, Url, bRequireAuth, bAuthenticated, OnDone, Attempt](FHttpRequestPtr CompletedRequest, FHttpResponsePtr Response, bool bConnected)
		{
			if (const TSharedPtr<FFabCatalogClient> Client = WeakThis.Pin())
			{
				Client->InFlightRequests.RemoveSingleSwap(CompletedRequest.ToSharedRef());
			}

			if (!bConnected || !Response.IsValid())
			{
				UE_LOGF(LogFabToolset, Error, "Fab catalog request did not complete: %ls", *Url);
				OnDone(false, FString(), 0, NotReachableMessage);
				return;
			}

			const int32 StatusCode = Response->GetResponseCode();
			const FString ResponseBody = Response->GetContentAsString();

			if (StatusCode >= 200 && StatusCode <= 299)
			{
				UE_LOGF(LogFabToolset, Verbose, "Fab catalog response: HTTP %d, %d bytes - %ls", StatusCode, ResponseBody.Len(), *Url);
				OnDone(true, ResponseBody, StatusCode, FString());
				return;
			}

			// The content type separates a JSON error from Fab from an HTML challenge or proxy page
			// in front of it, without writing the payload.
			UE_LOGF(LogFabToolset, Error, "Fab catalog response: HTTP %d, %d bytes of %ls - %ls",
				StatusCode,
				ResponseBody.Len(),
				*Response->GetContentType(),
				*Url);

			// Error bodies only: a successful one can carry signed download urls or the user's library, and
			// an error one carries Fab's reason for the failure. Verbose, because it can still be a page of HTML.
			UE_LOGF(LogFabToolset, Verbose, "Fab catalog response body (HTTP %d) - %ls\n%ls", StatusCode, *Url, *ResponseBody);

			if (StatusCode == 401 && bAuthenticated && Attempt == ERequestAttempt::First)
			{
				// One retry, restricted to requests that actually sent a bearer. An anonymous 401
				// from these routes means the header was malformed, not that it was stale.
				//
				// A route that needs sign-in re-reads the token, which only helps when EOS renewed it
				// between the two calls - this does not force a refresh. A route that answers
				// anonymously leaves the token off instead: a stale EOS token, or a custom token meant
				// for another backend, would be refused the same way twice, and the anonymous answer
				// is all the caller needs.
				if (const TSharedPtr<FFabCatalogClient> Client = WeakThis.Pin())
				{
					UE_LOGF(LogFabToolset, Verbose, "Fab catalog request unauthorized, retrying %ls - %ls",
						bRequireAuth ? TEXT("with a refreshed token") : TEXT("without a token"),
						*Url);
					Client->SendRequest(
						Url,
						bRequireAuth,
						OnDone,
						bRequireAuth ? ERequestAttempt::RetryWithFreshToken : ERequestAttempt::RetryAnonymous);
					return;
				}
			}

			// A 401 on the anonymous retry still follows a refused bearer, and sign-in would hand back the same token.
			const bool bWasAuthenticated = bAuthenticated || (StatusCode == 401 && Attempt == ERequestAttempt::RetryAnonymous);
			OnDone(false, ResponseBody, StatusCode, DescribeFailure(StatusCode, ResponseBody, bWasAuthenticated));
		});

	// Ahead of ProcessRequest, which can complete a request that fails to start before it returns.
	InFlightRequests.Add(Request);

	// The return value is not a second failure path: a request that fails to start still completes,
	// through the handler above, so settling it here as well would run OnDone twice.
	Request->ProcessRequest();
}

void FFabCatalogClient::SendSignedInRequest(const FString& Url, FResponseHandler OnDone)
{
	IFabModule* const FabModule = IFabModule::GetPtr();
	if (!FabModule)
	{
		OnDone(false, FString(), 0, FabShutDownMessage);
		return;
	}

	// Signed in first, rather than letting the request fail and reporting it. The library and download
	// routes answer for one account, and listing details price licenses only for a signed-in user, so
	// an unauthenticated call is never the useful thing to send.
	const TWeakPtr<FFabCatalogClient> WeakThis = AsWeak();

	FabModule->EnsureSignedIn(FFabSignInDelegate::CreateLambda(
		[WeakThis, Url, OnDone](EFabSignInResult Result)
		{
			switch (Result)
			{
			case EFabSignInResult::SignedIn:
				break;

			case EFabSignInResult::NotSignedIn:
				OnDone(false, FString(), 0, NotSignedInMessage);
				return;

			// Without a platform no sign-in can succeed, so the not-signed-in message would only send the
			// caller to fab_sign_in and back.
			case EFabSignInResult::Unavailable:
				OnDone(false, FString(), 0, SignInUnavailableMessage);
				return;

			case EFabSignInResult::InsecureHost:
				OnDone(false, FString(), 0, InsecureHostMessage);
				return;
			}

			const TSharedPtr<FFabCatalogClient> Client = WeakThis.Pin();
			if (!Client.IsValid())
			{
				// The client was released before the sign-in settled. Answered rather than dropped,
				// so that the caller does not wait for the rest of the session.
				OnDone(false, FString(), 0, FabShutDownMessage);
				return;
			}

			Client->SendRequest(Url, /*bRequireAuth*/ true, OnDone);
		}));
}

void FFabCatalogClient::SearchCatalog(const FFabCatalogSearchFilter& Filter, FFabCatalogSearchDelegate OnComplete)
{
	const FString Host = GetApiHost();
	if (Host.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, FFabCatalogPage(), TEXT("No Fab environment is configured."));
		return;
	}

	FQueryStringBuilder Query;
	Query.Add(TEXT("q"), Filter.Query.Left(MaxQueryLength));
	Query.Add(TEXT("asset_formats"), Filter.AssetFormats.IsEmpty() ? UnrealAssetFormat : FString::Join(Filter.AssetFormats, TEXT(",")));
	Query.Add(TEXT("listing_types"), Filter.ListingTypes);
	Query.Add(TEXT("categories"), Filter.Categories);
	Query.Add(TEXT("sellers"), Filter.Sellers);
	Query.Add(TEXT("excluded_sellers"), Filter.ExcludedSellers);
	Query.Add(TEXT("licenses"), Filter.Licenses);
	Query.Add(TEXT("tags"), Filter.Tags);
	Query.Add(TEXT("sort_by"), Filter.SortBy);
	Query.AddIfSet(TEXT("is_free"), Filter.bFreeOnly);

	if (Filter.MinAverageRating != 0)
	{
		Query.Add(TEXT("min_average_rating"), Filter.MinAverageRating);
	}

	Query.Add(TEXT("count"), ResolveResultCount(Filter.MaxResults));
	Query.Add(TEXT("cursor"), Filter.Cursor);

	const FString Url = Host + CatalogSearchPath + Query.ToString();
	const TWeakPtr<FFabCatalogClient> WeakThis = AsWeak();

	SendRequest(
		Url,
		/*bRequireAuth*/ false,
		[OnComplete, WeakThis, Host](bool bOk, const FString& Body, int32, const FString& Error)
		{
			if (!bOk)
			{
				OnComplete.ExecuteIfBound(false, FFabCatalogPage(), Error);
				return;
			}

			FFabCatalogPage Page;
			FString ParseError;
			if (!FabCatalogParser::ParseSearchPage(Body, Page, ParseError))
			{
				OnComplete.ExecuteIfBound(false, FFabCatalogPage(), ParseError);
				return;
			}

			if (const TSharedPtr<FFabCatalogClient> Client = WeakThis.Pin())
			{
				Client->RememberQuixelListings(Host, Page);
			}

			OnComplete.ExecuteIfBound(true, Page, FString());
		});
}

void FFabCatalogClient::GetListingDetail(const FString& ListingUid, FFabListingDetailDelegate OnComplete)
{
	// The detail passed with a failure: nothing in it but why.
	const auto Failed = [](EFabCatalogFailure Failure)
	{
		FFabListingDetail Detail;
		Detail.Failure = Failure;
		return Detail;
	};

	if (ListingUid.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, Failed(EFabCatalogFailure::Other), TEXT("No listing was specified."));
		return;
	}

	if (IsDotSegment(ListingUid))
	{
		OnComplete.ExecuteIfBound(false, Failed(EFabCatalogFailure::Other), NotAListingUidMessage);
		return;
	}

	const FString Host = GetApiHost();
	if (Host.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, Failed(EFabCatalogFailure::Other), TEXT("No Fab environment is configured."));
		return;
	}

	// Encoded because the uid lands in the path rather than the query: an id carrying a slash would
	// otherwise address a different route entirely. Encoding leaves '.' alone, which is why the dot
	// segments are refused above.
	const FString Url = Host + ListingDetailPath + FGenericPlatformHttp::UrlEncode(ListingUid);
	const TWeakPtr<FFabCatalogClient> WeakThis = AsWeak();

	// Signed in, as the library search is: the route answers anonymously, but without prices.
	SendSignedInRequest(
		Url,
		[OnComplete, Failed, WeakThis, Host](bool bOk, const FString& Body, int32 StatusCode, const FString& Error)
		{
			if (!bOk)
			{
				OnComplete.ExecuteIfBound(false, Failed(ClassifyFailure(StatusCode, Body)), Error);
				return;
			}

			FFabListingDetail Detail;
			FString ParseError;
			if (!FabCatalogParser::ParseListingDetail(Body, Detail, ParseError))
			{
				OnComplete.ExecuteIfBound(false, Failed(EFabCatalogFailure::Other), ParseError);
				return;
			}

			if (const TSharedPtr<FFabCatalogClient> Client = WeakThis.Pin(); Client.IsValid() && Detail.bHasSellerIdentity)
			{
				Client->RememberQuixelListing(Host, Detail.Uid, Detail.bIsQuixel);
			}

			OnComplete.ExecuteIfBound(true, Detail, FString());
		});
}

void FFabCatalogClient::SearchLibrary(const FFabOwnedListingFilter& Filter, FFabOwnedListingDelegate OnComplete)
{
	const FString Host = GetApiHost();
	if (Host.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, FFabOwnedListingPage(), TEXT("No Fab environment is configured."));
		return;
	}

	FQueryStringBuilder Query;
	Query.Add(TEXT("q"), Filter.Query.Left(MaxQueryLength));

	// Not defaulted here, unlike the catalog search: the reason to ask the library is usually to see
	// everything the user owns, and narrowing to Unreal by default would hide the other formats.
	Query.Add(TEXT("asset_formats"), FString::Join(Filter.AssetFormats, TEXT(",")));

	Query.Add(TEXT("listing_types"), Filter.ListingTypes);
	Query.Add(TEXT("categories"), Filter.Categories);
	Query.Add(TEXT("sellers"), Filter.Sellers);
	Query.Add(TEXT("excluded_sellers"), Filter.ExcludedSellers);
	Query.Add(TEXT("licenses"), Filter.Licenses);
	Query.Add(TEXT("tags"), Filter.Tags);
	Query.Add(TEXT("added_since"), Filter.AddedSince);

	if (Filter.MinAverageRating != 0)
	{
		Query.Add(TEXT("min_average_rating"), Filter.MinAverageRating);
	}

	Query.Add(TEXT("sort_by"), Filter.SortBy);
	Query.Add(TEXT("count"), ResolveResultCount(Filter.MaxResults));
	Query.Add(TEXT("cursor"), Filter.Cursor);

	const FString Url = Host + LibrarySearchPath + Query.ToString();
	const TWeakPtr<FFabCatalogClient> WeakThis = AsWeak();

	SendSignedInRequest(
		Url,
		[OnComplete, WeakThis, Host](bool bOk, const FString& Body, int32, const FString& Error)
		{
			if (!bOk)
			{
				OnComplete.ExecuteIfBound(false, FFabOwnedListingPage(), Error);
				return;
			}

			FFabOwnedListingPage Page;
			FString ParseError;
			if (!FabCatalogParser::ParseOwnedListingPage(Body, Page, ParseError))
			{
				OnComplete.ExecuteIfBound(false, FFabOwnedListingPage(), ParseError);
				return;
			}

			// Including listings no longer public, whose detail answers 404: this is the answer that can
			// still say how such a listing's gltf archive imports.
			if (const TSharedPtr<FFabCatalogClient> Client = WeakThis.Pin())
			{
				Client->RememberQuixelListings(Host, Page);
			}

			OnComplete.ExecuteIfBound(true, Page, FString());
		});
}

void FFabCatalogClient::GetDownloadInfo(const FFabDownloadInfoRequest& Request, FFabDownloadInfoDelegate OnComplete)
{
	if (Request.ListingUid.IsEmpty() || Request.AssetFormat.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, FFabDownloadInfo(), TEXT("A listing and an asset format are both required."));
		return;
	}

	if (IsDotSegment(Request.ListingUid))
	{
		OnComplete.ExecuteIfBound(false, FFabDownloadInfo(), NotAListingUidMessage);
		return;
	}

	const FString Host = GetApiHost();
	if (Host.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, FFabDownloadInfo(), TEXT("No Fab environment is configured."));
		return;
	}

	// camelCase, unlike the search routes, because that is how this route's schema names them.
	FQueryStringBuilder Query;
	Query.Add(TEXT("assetFormat"), Request.AssetFormat);
	Query.Add(TEXT("engineVersion"), Request.EngineVersion);

	if (Request.AssetFormat == UnrealAssetFormat)
	{
		Query.Add(TEXT("platform"), GetPlatformName());
	}

	// Encoded for the same reason as in GetListingDetail: the uid is a path segment.
	const FString Url = Host + ListingDetailPath + FGenericPlatformHttp::UrlEncode(Request.ListingUid)
		+ DownloadInfoPathSuffix + Query.ToString();

	SendSignedInRequest(
		Url,
		[OnComplete, Host](bool bOk, const FString& Body, int32 StatusCode, const FString& Error)
		{
			if (!bOk)
			{
				OnComplete.ExecuteIfBound(false, FFabDownloadInfo(), DescribeDownloadInfoFailure(StatusCode, Body, Error));
				return;
			}

			// The internal share is taken in every environment, because only the Fab module can see which
			// one this is, and IFabModule::InstallAsset and InstallPlugin refuse the share outside Gamedev.
			// They read the environment at install time, so an answer from before a switch is not used:
			// switching to Gamedev while a Prod request is in flight must not let its answer reach the share.
			// install_fab_listing checks the host again before it installs, for the gltf archive that waits on
			// a listing detail request first.
			if (GetApiHost() != Host)
			{
				OnComplete.ExecuteIfBound(false, FFabDownloadInfo(), TEXT("The Fab environment changed while this request was in progress. Try again."));
				return;
			}

			FFabDownloadInfo Info;
			FString ParseError;
			if (!FabCatalogParser::ParseDownloadInfo(Body, Info, ParseError, EFabDownloadSources::HttpsAndInternalShare))
			{
				OnComplete.ExecuteIfBound(false, FFabDownloadInfo(), ParseError);
				return;
			}

			OnComplete.ExecuteIfBound(true, Info, FString());
		});
}

void FFabCatalogClient::SearchSellers(const FFabSellerSearchFilter& Filter, FFabSellerSearchDelegate OnComplete)
{
	const FString Host = GetApiHost();
	if (Host.IsEmpty())
	{
		OnComplete.ExecuteIfBound(false, FFabSellerPage(), TEXT("No Fab environment is configured."));
		return;
	}

	FQueryStringBuilder Query;
	Query.Add(TEXT("q"), Filter.Query);
	Query.Add(TEXT("count"), ResolveResultCount(Filter.MaxResults));
	Query.Add(TEXT("cursor"), Filter.Cursor);

	SendRequest(
		Host + SellerSearchPath + Query.ToString(),
		/*bRequireAuth*/ false,
		[OnComplete](bool bOk, const FString& Body, int32 StatusCode, const FString& Error)
		{
			if (!bOk)
			{
				// DescribeFailure's 404 names a listing, and this route looks up none: the gate, or a
				// deployment without the route.
				OnComplete.ExecuteIfBound(false, FFabSellerPage(), StatusCode == 404
					? AppendServerDetail(
						TEXT("Fab's seller search is not available: this Fab deployment may not have it yet, or this "
							 "account does not have the agents API enabled."),
						FabCatalogParser::ParseErrorDetail(Body))
					: Error);
				return;
			}

			FFabSellerPage Page;
			FString ParseError;
			if (!FabCatalogParser::ParseSellerPage(Body, Page, ParseError))
			{
				OnComplete.ExecuteIfBound(false, FFabSellerPage(), ParseError);
				return;
			}

			OnComplete.ExecuteIfBound(true, Page, FString());
		});
}
