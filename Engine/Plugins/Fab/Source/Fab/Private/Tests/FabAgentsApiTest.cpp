// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FabAgentsApi.h"
#include "FabSettings.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const auto AgentsApiTestFlags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;
}

BEGIN_DEFINE_SPEC(FFabAgentsApiSpec, "Fab.AgentsApi", AgentsApiTestFlags)
	FString SavedCustomAuthToken;
END_DEFINE_SPEC(FFabAgentsApiSpec)

void FFabAgentsApiSpec::Define()
{
	Describe("Routes the token goes to", [this]()
	{
		It("takes a route under /p/agents/ with an encoded query", [this]()
		{
			TestTrue(TEXT("search"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/sellers/search?q=quixel%20megascans&count=24")));
			TestTrue(TEXT("download info"), FabAgentsApi::IsAgentsRoute(
				TEXT("/p/agents/listings/9d3f2a1b-4c5e-4f70-8a1b-2c3d4e5f6a7b/download-info?assetFormat=gltf&engineVersion=UE_5.9")));
			TestTrue(TEXT("no query"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/library/search")));
		});

		It("refuses a route that could lead the token elsewhere", [this]()
		{
			TestFalse(TEXT("empty"), FabAgentsApi::IsAgentsRoute(FString()));
			TestFalse(TEXT("another route"), FabAgentsApi::IsAgentsRoute(TEXT("/e/accounts/me")));
			TestFalse(TEXT("a longer prefix"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agentsx/search")));
			TestFalse(TEXT("no leading slash"), FabAgentsApi::IsAgentsRoute(TEXT("p/agents/search")));
			TestFalse(TEXT("another case"), FabAgentsApi::IsAgentsRoute(TEXT("/P/agents/search")));
			TestFalse(TEXT("a scheme and host"), FabAgentsApi::IsAgentsRoute(TEXT("https://example.com/p/agents/search")));
			TestFalse(TEXT("another host"), FabAgentsApi::IsAgentsRoute(TEXT("//example.com/p/agents/search")));
			TestFalse(TEXT("dot dot"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/../e/accounts/me")));
			TestFalse(TEXT("dot dot at the end"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/listings/..")));
			TestFalse(TEXT("dot dot before the query"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/..?q=x")));
			TestFalse(TEXT("dot"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/./search")));
			TestFalse(TEXT("encoded dot dot"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/%2e%2e/e/accounts/me")));
			TestFalse(TEXT("encoded slash"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/listings%2f..%2f..%2fe")));
			TestFalse(TEXT("backslash"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/..\\e\\accounts")));
			TestFalse(TEXT("space in the path"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/listings/a b")));
			TestFalse(TEXT("not ASCII"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/listings/caf\u00e9")));
		});

		It("refuses a query that is not encoded", [this]()
		{
			TestFalse(TEXT("space"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/sellers/search?q=quixel megascans")));
			TestFalse(TEXT("line break"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/sellers/search?q=x\r\nHost: example.com")));
			TestFalse(TEXT("fragment"), FabAgentsApi::IsAgentsRoute(TEXT("/p/agents/sellers/search?q=x#y")));
		});

		// A custom token is the one token a test can set. Without a token, every url gets none, and the
		// refusals below would pass even if the checks were gone.
		Describe("with a token to give", [this]()
		{
			BeforeEach([this]()
			{
				UFabSettings* const Settings = GetMutableDefault<UFabSettings>();
				SavedCustomAuthToken = Settings->CustomAuthToken;
				Settings->CustomAuthToken = TEXT("test-token");
			});

			AfterEach([this]()
			{
				GetMutableDefault<UFabSettings>()->CustomAuthToken = SavedCustomAuthToken;
			});

			It("gives the token for an agents route on the configured host", [this]()
			{
				TestEqualSensitive(TEXT("agents route"),
					FabAgentsApi::GetAuthTokenForUrl(FabAgentsApi::GetApiHost() + TEXT("/p/agents/library/search")),
					TEXT("test-token"));
			});

			It("gives no token for a url on another host, whatever its route", [this]()
			{
				TestTrue(TEXT("another host"), FabAgentsApi::GetAuthTokenForUrl(TEXT("https://example.com/p/agents/library/search")).IsEmpty());
				TestTrue(TEXT("a host that begins with the configured one"),
					FabAgentsApi::GetAuthTokenForUrl(FabAgentsApi::GetApiHost() + TEXT(".example.com/p/agents/library/search")).IsEmpty());
			});

			It("gives no token for a route outside the agents API on the configured host", [this]()
			{
				TestTrue(TEXT("another route"), FabAgentsApi::GetAuthTokenForUrl(FabAgentsApi::GetApiHost() + TEXT("/e/accounts/me")).IsEmpty());
				TestTrue(TEXT("dot dot"), FabAgentsApi::GetAuthTokenForUrl(FabAgentsApi::GetApiHost() + TEXT("/p/agents/../e/accounts/me")).IsEmpty());
			});
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
