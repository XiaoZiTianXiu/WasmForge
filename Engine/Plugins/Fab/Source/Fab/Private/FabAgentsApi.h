// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "FabModule.h"

/**
 * What IFabModule lends FabToolset for its requests to the /p/agents routes: the API host, the token
 * and the sign-in. FabToolset sends the requests and reads the answers itself; the EOS session and the
 * Fab settings stay in this module, which the Fab tab shares.
 */
namespace FabAgentsApi
{
	/** See IFabModule::GetAgentsApiHost. */
	FString GetApiHost();

	/**
	 * Whether RouteAndQuery - a path and query, without the host - is a route GetAuthTokenForUrl gives
	 * the token for: under /p/agents/, with no "." or ".." segment, a path of letters, digits and
	 * "/-._~" only, and a query of only what RFC 3986 allows in one. Public so that it can be tested.
	 */
	bool IsAgentsRoute(const FString& RouteAndQuery);

	/** See IFabModule::GetAuthTokenForUrl. */
	FString GetAuthTokenForUrl(const FString& Url);

	/** See IFabModule::EnsureSignedIn. */
	void EnsureSignedIn(FFabSignInDelegate OnComplete);
}
