// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "FabCatalogTypes.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

class IHttpRequest;

/**
 * Reads the Fab catalog and the signed-in user's library, finds sellers, and resolves downloads,
 * over the /p/agents routes.
 *
 * Sends the requests and reads the answers itself. The Fab module lends what only it has: the API host
 * for the environment in Fab settings, the sign-in, and the token - see IFabModule::GetAgentsApiHost.
 *
 * Everything is keyed on listing uids, and the server does the filtering. A listing reaches an
 * install through GetDownloadInfo, which resolves one format of it to a manifest or to files.
 *
 * These routes sit behind the ff_agents_api feature gate, which is refused as a 404 rather than a
 * 403 - so on an account without the flag every call here fails as though the thing asked for did
 * not exist. The status cannot tell the two apart, so DescribeFailure offers both readings and
 * passes on the server's own message, which is the only thing that can.
 *
 * Shared-from-this because completions arrive on a later tick, and a sign-in can settle after
 * FabToolset has released this.
 */
class FFabCatalogClient : public TSharedFromThis<FFabCatalogClient>
{
public:
	/** The client the tools share, or null outside FabToolset's StartupModule and ShutdownModule. Game thread only. */
	static FFabCatalogClient* Get();

	/** Creates the client Get returns. Called by FabToolset's StartupModule. */
	static void Startup();

	/** Releases the client Get returns, cancelling every request it still has in flight. Called by FabToolset's ShutdownModule. */
	static void Shutdown();

	/**
	 * Cancels every request still in flight without answering it. A caller's delegate may belong to a
	 * module that has shut down too, and a module unloaded after this would leave the completion
	 * pointing at freed code.
	 */
	~FFabCatalogClient();

	/**
	 * Searches the whole Fab catalog, not just what the user owns.
	 *
	 * Signing in is not required - the route authenticates optionally and answers anonymously
	 * without a bearer, at a lower throttle. A token is sent when one is available, because the
	 * results are the caller's own account's otherwise-identical view at the higher rate.
	 *
	 * One page only: the server applies the filters, so a first page of results is an answer rather
	 * than a fragment of one, and paging past it is the caller's decision to make with the returned
	 * cursor.
	 *
	 * Reports no ownership. A listing found here resolves through GetDownloadInfo only once the user
	 * owns it - SearchLibrary is what says whether they do.
	 *
	 * OnComplete is invoked exactly once, on the game thread, while FabToolset runs. A request still
	 * in flight when it shuts down is cancelled without one.
	 */
	void SearchCatalog(const FFabCatalogSearchFilter& Filter, FFabCatalogSearchDelegate OnComplete);

	/**
	 * Fetches full detail for one listing: description, tags, licenses and their prices, ratings.
	 *
	 * Live listings only: anything unpublished or private answers 404, which is indistinguishable by
	 * status from a uid that never existed. A mature listing the caller may not see answers 403,
	 * "Mature content hidden for user". A failure passes its EFabCatalogFailure in the detail's Failure.
	 *
	 * Engine versions, platforms and distribution method only where the route reports technicalSpecs -
	 * see FFabListingDetail::AssetFormats.
	 *
	 * OnComplete is invoked exactly once, on the game thread, while FabToolset runs. A call still
	 * waiting on the sign-in or on Fab when it shuts down is dropped without one.
	 */
	void GetListingDetail(const FString& ListingUid, FFabListingDetailDelegate OnComplete);

	/**
	 * Searches the signed-in user's Fab library, across every format they own.
	 *
	 * Requires a signed-in account, and signs in first if nothing is - unlike the two catalog
	 * routes, there is no anonymous view of someone's library. Only the not-signed-in failure, whose
	 * error asks the user to sign in, is fixed by IFabModule::SignIn. Sign-in being unavailable in this
	 * editor, or a token Fab refused, is not.
	 *
	 * Results are eventually consistent: the route kicks off a resync as it answers, so a purchase
	 * made moments ago may not appear on the first call.
	 *
	 * OnComplete is invoked exactly once, on the game thread, while FabToolset runs. A call still
	 * waiting on the sign-in or on Fab when it shuts down is dropped without one.
	 */
	void SearchLibrary(const FFabOwnedListingFilter& Filter, FFabOwnedListingDelegate OnComplete);

	/**
	 * Resolves one format of a listing to what an install fetches.
	 *
	 * Requires a signed-in account that may download the format, and signs in first if nothing is.
	 * For the Unreal format the request also names the platform this editor runs on, because that
	 * format builds per platform as well as per engine version.
	 *
	 * What Fab resolves to decides where each download goes. A Manifest download goes to
	 * IFabModule::InstallAsset with AssetType "unreal-engine", or to IFabModule::InstallPlugin for a
	 * code plugin. A File download goes to InstallAsset with the matching type - glb, gltf, fbx or
	 * metahuman. Either way the listing uid is the asset id, as the Fab tab passes it.
	 *
	 * Takes https and the internal build share, which only Gamedev serves. The install refuses the
	 * share in every other environment, which only the Fab module can see.
	 *
	 * The urls in the result are signed and expire within minutes, so resolve immediately before
	 * installing rather than ahead of time.
	 *
	 * OnComplete is invoked exactly once, on the game thread, while FabToolset runs. A call still
	 * waiting on the sign-in or on Fab when it shuts down is dropped without one.
	 */
	void GetDownloadInfo(const FFabDownloadInfoRequest& Request, FFabDownloadInfoDelegate OnComplete);

	/**
	 * Finds sellers by name, for the seller ids that SearchCatalog's and SearchLibrary's seller filters take.
	 *
	 * Signing in is not required, as for SearchCatalog, and a token is sent when one is available. Only
	 * sellers with at least one published listing are returned, and a seller whose name matches exactly
	 * comes first. The route sits behind the ff_agents_api gate too, so its 404 is described as a missing
	 * route rather than a missing listing.
	 *
	 * OnComplete is invoked exactly once, on the game thread, while FabToolset runs. A request still
	 * in flight when it shuts down is cancelled without one.
	 */
	void SearchSellers(const FFabSellerSearchFilter& Filter, FFabSellerSearchDelegate OnComplete);

	/** The EFabCatalogFailure of a failed response. StatusCode 0 is a request that never got an answer. */
	static EFabCatalogFailure ClassifyFailure(int32 StatusCode, const FString& Body);

	/**
	 * Whether an earlier search, library or detail answer in this editor session, from the API host
	 * currently configured, that named the listing's seller reported the listing as Quixel Megascans
	 * content. Unset when no such answer named it.
	 *
	 * Derived from the seller's sellerId or uid in Fab's own answers - see FFabCatalogListing::bIsQuixel - and never
	 * from anything a caller says. For the one decision listing detail is otherwise needed for, when
	 * detail will not show the listing: which import a gltf archive needs.
	 */
	TOptional<bool> FindKnownQuixelListing(const FString& ListingUid) const;

	/** FindKnownQuixelListing for a given API host. Public so that the memory can be checked directly. */
	TOptional<bool> FindKnownQuixelListing(const FString& ApiHost, const FString& ListingUid) const;

	/**
	 * Records what an answer from ApiHost said about the listings it named. A listing whose seller the
	 * answer did not name is left as it was, never recorded as not Megascans. Game thread only.
	 */
	void RememberQuixelListings(const FString& ApiHost, const FFabCatalogPage& Page);
	void RememberQuixelListings(const FString& ApiHost, const FFabOwnedListingPage& Page);

	/** Records one answer from ApiHost that named the listing's seller. Game thread only. */
	void RememberQuixelListing(const FString& ApiHost, const FString& ListingUid, bool bIsQuixel);

private:
	/** Response body, HTTP status, and a message already phrased for a user. */
	using FResponseHandler = TFunction<void(bool /*bOk*/, const FString& /*Body*/, int32 /*StatusCode*/, const FString& /*Error*/)>;

	/** Which try of a request this is. A request gets at most one retry, of one kind. */
	enum class ERequestAttempt : uint8
	{
		First,

		/** After a 401 on a route that needs sign-in: the token is read again, in case EOS renewed it. */
		RetryWithFreshToken,

		/** After a 401 on a route that answers anonymously: the token Fab refused is left off. */
		RetryAnonymous,
	};

	/**
	 * Issues a GET, bearing a freshly copied auth token when one is available.
	 *
	 * The token is asked for per request rather than cached: it lives 120 minutes, so a cached one
	 * goes stale inside a single editor session. OnDone runs exactly once, including for a request
	 * that fails to start.
	 *
	 * @param bRequireAuth fails without issuing the request when there is no token to send. False
	 *        sends the request anonymously instead, which the catalog routes accept; the Authorization
	 *        header is then omitted entirely rather than sent empty, because these routes answer a
	 *        malformed bearer with a 401 where they would have answered no bearer at all.
	 * @param Attempt First for every caller. The retry values are this function's own, for its one
	 *        retry after a 401.
	 */
	void SendRequest(const FString& Url, bool bRequireAuth, FResponseHandler OnDone, ERequestAttempt Attempt = ERequestAttempt::First);

	/** Signs in if needed, through IFabModule::EnsureSignedIn, then issues an authenticated GET. OnDone reports a failed sign-in too. */
	void SendSignedInRequest(const FString& Url, FResponseHandler OnDone);

	/**
	 * Turns a non-2xx response into a message worth showing.
	 *
	 * Tells the caller to sign in only when signing in could help: an anonymous 401. A 404 offers
	 * both the feature gate and a genuine miss, followed by the server's message when there is one.
	 */
	static FString DescribeFailure(int32 StatusCode, const FString& Body, bool bWasAuthenticated);

	/** IFabModule::GetAgentsApiHost, or empty when the Fab module is not loaded. */
	static FString GetApiHost();

	/** Windows, Mac or Linux, as download-info names the platform. */
	static FString GetPlatformName();

	/** Issued and not yet completed, so that the destructor can cancel them. Game thread only. */
	TArray<TSharedRef<IHttpRequest>> InFlightRequests;

	/**
	 * See FindKnownQuixelListing. Keyed by API host and listing uid, so that one environment's answer
	 * never stands for another's. Holds only answers that named the seller. Bounded: emptied when it
	 * grows past a limit, since losing it costs only the fallback it serves. Game thread only.
	 */
	TMap<FString, bool> KnownQuixelListings;
};
