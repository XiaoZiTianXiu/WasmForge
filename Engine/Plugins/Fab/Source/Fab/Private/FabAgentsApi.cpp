// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabAgentsApi.h"

#include "FabAuthentication.h"
#include "FabSettings.h"

#include "Misc/AsciiSet.h"

namespace
{
	/** Where every route the token goes to starts. */
	const FString AgentsRoutePrefix = TEXT("/p/agents/");

	/**
	 * What an agents path may hold: RFC 3986's unreserved characters and the slash. Percent-encoding is
	 * left out, so the server cannot decode an encoded dot or slash into a route outside /p/agents/.
	 */
	constexpr FAsciiSet AgentsPathChars("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/");

	/** What RFC 3986 allows in a query. An encoded query passes, and a space, '#' or control character does not. */
	constexpr FAsciiSet AgentsQueryChars = AgentsPathChars | FAsciiSet("%!$&'()*+,;=:@?");
}

FString FabAgentsApi::GetApiHost()
{
	const UFabSettings* const Settings = GetDefault<UFabSettings>();

	// McpTest sends only the agents routes to the live origin. It takes the Prod sign-in, so the
	// Fab tab, EOS and the /e/ routes stay on Prod.
	if (Settings->Environment == EFabEnvironment::McpTest)
	{
		return TEXT("https://fab.daec.live.use1a.on.epicgames.com");
	}

	// The API host, not the browser origin - and for CustomUrl the two genuinely differ, because
	// the browser value carries the plugin's page route and the REST paths are rooted at the origin.
	return Settings->GetApiUrlFromEnvironment();
}

bool FabAgentsApi::IsAgentsRoute(const FString& RouteAndQuery)
{
	if (!RouteAndQuery.StartsWith(AgentsRoutePrefix, ESearchCase::CaseSensitive))
	{
		return false;
	}

	int32 QueryStart = INDEX_NONE;
	RouteAndQuery.FindChar(TEXT('?'), QueryStart);

	const FStringView Path = FStringView(RouteAndQuery).Left(QueryStart == INDEX_NONE ? RouteAndQuery.Len() : QueryStart);
	if (!FAsciiSet::HasOnly(Path, AgentsPathChars))
	{
		return false;
	}

	// The HTTP layer resolves a dot segment before sending, which would lead out of /p/agents/. Every
	// segment follows a slash, so one more slash at the end puts each between two.
	const FString SlashedPath = FString(Path) + TEXT("/");
	if (SlashedPath.Contains(TEXT("/./")) || SlashedPath.Contains(TEXT("/../")))
	{
		return false;
	}

	return QueryStart == INDEX_NONE || FAsciiSet::HasOnly(FStringView(RouteAndQuery).Mid(QueryStart + 1), AgentsQueryChars);
}

FString FabAgentsApi::GetAuthTokenForUrl(const FString& Url)
{
	// Checked here rather than left to the caller, so that a mistake in one cannot hand the user's
	// token to another host or to a route outside the agents API.
	const FString Host = GetApiHost();
	if (Host.IsEmpty() || !Url.StartsWith(Host, ESearchCase::CaseSensitive) || !IsAgentsRoute(Url.RightChop(Host.Len())))
	{
		return FString();
	}

	return FabAuthentication::GetApiAuthTokenForUrl(Url);
}

void FabAgentsApi::EnsureSignedIn(FFabSignInDelegate OnComplete)
{
	// A custom token stands in for the EOS session - it exists for backends that do not know the
	// EOS identity - so there is no session to wait for, and requiring one would refuse the very
	// setup the token is for.
	if (FabAuthentication::HasCustomAuthToken())
	{
		OnComplete.ExecuteIfBound(EFabSignInResult::SignedIn);
		return;
	}

	// Decided before signing in: without a custom token nothing is sent to a host that is not
	// https, so a sign-in could only delay the same refusal - or, if it failed, report the wrong
	// cause.
	if (!FabAuthentication::CanSendAuthTokenTo(GetApiHost()))
	{
		OnComplete.ExecuteIfBound(EFabSignInResult::InsecureHost);
		return;
	}

	// Without a platform no sign-in can succeed, so reporting it as not signed in would only send the
	// caller to SignIn and back.
	if (!FabAuthentication::IsInitialized())
	{
		OnComplete.ExecuteIfBound(EFabSignInResult::Unavailable);
		return;
	}

	// The token is checked as well, because EOS can still list an account whose token it can no
	// longer give, and SignedIn promises one.
	FabAuthentication::EnsureLoggedIn([OnComplete](bool bSignedIn)
	{
		const bool bHasToken = bSignedIn && !FabAuthentication::GetApiAuthToken().IsEmpty();
		OnComplete.ExecuteIfBound(bHasToken ? EFabSignInResult::SignedIn : EFabSignInResult::NotSignedIn);
	});
}
