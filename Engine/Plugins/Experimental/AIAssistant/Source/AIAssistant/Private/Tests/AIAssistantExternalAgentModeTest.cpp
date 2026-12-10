// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"

#include "AIAssistantConfig.h"
#include "AIAssistantExternalAgentMode.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

BEGIN_DEFINE_SPEC(FAIAssistantExternalAgentModeTest,
	"AIAssistant.Assistant.ExternalAgentMode",
	AIAssistantTest::Flags)

	static void SetAgent(FConfig& Config, const FString& Command)
	{
		Config.Agent.Emplace().Command = Command;
	}
END_DEFINE_SPEC(FAIAssistantExternalAgentModeTest)

void FAIAssistantExternalAgentModeTest::Define()
{
	Describe(TEXT("IsExternalAgentModeRequested"), [this]() -> void
	{
		It(TEXT("Returns false for the default URL"), [this]() -> void
		{
			const FConfig Config = FConfig::Load(FString());
			TestEqual(TEXT("main_url"), Config.MainUrl, FConfig::DefaultMainUrl);
			TestFalse(
				TEXT("IsExternalAgentModeRequested"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Returns true for the parameter with no value"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent");
			TestTrue(
				TEXT("IsExternalAgentModeRequested"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Returns true for the parameter set to one"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent=1");
			TestTrue(
				TEXT("IsExternalAgentModeRequested"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Returns false for the parameter set to zero"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent=0");
			TestFalse(
				TEXT("IsExternalAgentModeRequested"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Returns false for the parameter set to false in any case"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent=false");
			TestFalse(
				TEXT("LowerCase"), IsExternalAgentModeRequested(Config.MainUrl));
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent=FALSE");
			TestFalse(
				TEXT("UpperCase"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Returns true when the parameter follows another"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?force_v2=1&externalAgent=1");
			TestTrue(
				TEXT("IsExternalAgentModeRequested"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Returns true when a fragment follows the parameter"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent=1#conversation");
			TestTrue(
				TEXT("IsExternalAgentModeRequested"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Returns false for a URL with no query string"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant");
			TestFalse(
				TEXT("IsExternalAgentModeRequested"), IsExternalAgentModeRequested(Config.MainUrl));
		});

		It(TEXT("Reads the parameter name the way the web page does"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalagent=1");
			TestFalse(
				TEXT("OtherCase"), IsExternalAgentModeRequested(Config.MainUrl));
			Config.MainUrl = TEXT("https://localhost/assistant#/route?externalAgent=1");
			TestFalse(
				TEXT("InFragment"), IsExternalAgentModeRequested(Config.MainUrl));
			Config.MainUrl = TEXT("https://localhost/assistant?external%41gent=1");
			TestTrue(
				TEXT("Encoded"), IsExternalAgentModeRequested(Config.MainUrl));
			Config.MainUrl = TEXT("https://localhost/assistant?%u0065xternalAgent=1");
			TestFalse(
				TEXT("UnicodeEscape"), IsExternalAgentModeRequested(Config.MainUrl));
		});
	});

	Describe(TEXT("IsAgentProcessHostEnabled"), [this]() -> void
	{
		It(TEXT("Returns true for the mode with an agent"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent=1");
			SetAgent(Config, TEXT("run-agent"));
			TestTrue(
				TEXT("IsAgentProcessHostEnabled"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Returns false for the mode with no agent"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant?externalAgent=1");
			TestFalse(
				TEXT("IsAgentProcessHostEnabled"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Returns true for an agent without the mode parameter"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://localhost/assistant");
			SetAgent(Config, TEXT("run-agent"));
			TestTrue(
				TEXT("IsAgentProcessHostEnabled"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Returns false for the default configuration"), [this]() -> void
		{
			const FConfig Config = FConfig::Load(FString());
			TestFalse(
				TEXT("IsAgentProcessHostEnabled"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Returns false for an agent on a remote HTTP main_url"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("http://example.com/assistant");
			SetAgent(Config, TEXT("run-agent"));
			TestFalse(
				TEXT("IsAgentProcessHostEnabled"), IsAgentProcessHostEnabled(Config));
		});
	});

	Describe(TEXT("CanMainUrlUseAgents"), [this]() -> void
	{
		It(TEXT("Allows HTTPS and HTTP from this machine"), [this]() -> void
		{
			TestTrue(TEXT("Https"), CanMainUrlUseAgents(TEXT("https://example.com/assistant")));
			TestTrue(TEXT("UppercaseHttps"), CanMainUrlUseAgents(TEXT("HTTPS://example.com/assistant")));
			TestFalse(TEXT("File"), CanMainUrlUseAgents(TEXT("file:///C:/assistant/index.html")));
			TestFalse(TEXT("LocalhostFile"), CanMainUrlUseAgents(TEXT("file://localhost/C:/assistant/index.html")));
			TestTrue(TEXT("Localhost"), CanMainUrlUseAgents(TEXT("http://localhost:4200/assistant")));
			TestTrue(TEXT("UppercaseLocalhost"), CanMainUrlUseAgents(TEXT("http://LOCALHOST/assistant")));
			TestTrue(TEXT("Loopback"), CanMainUrlUseAgents(TEXT("http://127.0.0.1:4200/assistant")));
		});

		It(TEXT("Refuses HTTP from other hosts, files and other schemes"), [this]() -> void
		{
			TestFalse(TEXT("RemoteHttp"), CanMainUrlUseAgents(TEXT("http://example.com/assistant")));
			TestFalse(TEXT("UppercaseRemoteHttp"), CanMainUrlUseAgents(TEXT("HTTP://example.com/assistant")));
			TestFalse(TEXT("LocalhostPrefix"), CanMainUrlUseAgents(TEXT("http://localhost.example.com/assistant")));
			TestFalse(TEXT("LoopbackPrefix"), CanMainUrlUseAgents(TEXT("http://127.0.0.1.example.com/assistant")));
			TestFalse(TEXT("UserInfo"), CanMainUrlUseAgents(TEXT("http://localhost:pw@example.com/assistant")));
			TestFalse(TEXT("UserInfoWithoutPassword"), CanMainUrlUseAgents(TEXT("http://localhost@example.com/assistant")));
			TestFalse(TEXT("NetworkShare"), CanMainUrlUseAgents(TEXT("file://server/share/assistant.html")));
			TestFalse(TEXT("UncNetworkShare"), CanMainUrlUseAgents(TEXT("file:////server/share/assistant.html")));
			TestFalse(TEXT("BackslashNetworkShare"), CanMainUrlUseAgents(TEXT("file:///\\\\server\\share\\assistant.html")));
			TestFalse(TEXT("LocalhostNetworkShare"), CanMainUrlUseAgents(TEXT("file://localhost//server/share/assistant.html")));
			TestFalse(TEXT("EscapedNetworkShare"), CanMainUrlUseAgents(TEXT("file:///%5C%5Cserver/share/assistant.html")));
			TestFalse(TEXT("EmptyFilePath"), CanMainUrlUseAgents(TEXT("file:///")));
			TestFalse(TEXT("Ftp"), CanMainUrlUseAgents(TEXT("ftp://example.com/assistant")));
			TestFalse(TEXT("Empty"), CanMainUrlUseAgents(FString()));
		});
	});

	Describe(TEXT("IsMainPageUrl"), [this]() -> void
	{
		const FString MainUrl = TEXT("https://assistant.example/embed-view/assistant/?force_v2=1");

		It(TEXT("Accepts pages inside the main page's directory on its site"), [this, MainUrl]() -> void
		{
			for (const TCHAR* Url : {
					TEXT("https://assistant.example/embed-view/assistant/unreal-engine/conversation/1"),
					TEXT("https://assistant.example/embed-view/assistant"),
					TEXT("https://ASSISTANT.example/embed-view/assistant/")})
			{
				TestTrue(Url, IsMainPageUrl(MainUrl, Url));
			}
		});

		It(TEXT("Rejects other directories, sites and schemes"), [this, MainUrl]() -> void
		{
			for (const TCHAR* Url : {
					TEXT("https://assistant.example/embed-view/documentation/page"),
					TEXT("https://assistant.example/EMBED-VIEW/assistant/"),
					TEXT("https://elsewhere.example/embed-view/assistant/"),
					TEXT("http://assistant.example/embed-view/assistant/"),
					TEXT("about:blank"),
					TEXT("")})
			{
				TestFalse(Url, IsMainPageUrl(MainUrl, Url));
			}
		});

		It(TEXT("Applies the directory rule to a secure scheme written in capitals"), [this]() -> void
		{
			const FString CapitalMainUrl = TEXT("HTTPS://assistant.example/embed-view/assistant/");
			TestTrue(TEXT("Inside"), IsMainPageUrl(CapitalMainUrl, TEXT("https://assistant.example/embed-view/assistant/page")));
			TestFalse(TEXT("Outside"), IsMainPageUrl(CapitalMainUrl, TEXT("https://assistant.example/community/forums")));
		});

		It(TEXT("Accepts only the main page itself outside the web"), [this]() -> void
		{
			const FString FileMainUrl = TEXT("file:///C:/assistant/embed.html?force_v2=1");
			TestTrue(TEXT("MainPage"), IsMainPageUrl(FileMainUrl, TEXT("file:///C:/assistant/embed.html#chat")));
			TestFalse(TEXT("OtherFile"), IsMainPageUrl(FileMainUrl, TEXT("file:///C:/assistant/other.html")));
			TestFalse(TEXT("OtherCase"), IsMainPageUrl(FileMainUrl, TEXT("file:///C:/assistant/EMBED.html")));
			TestTrue(TEXT("DriveLetterCase"), IsMainPageUrl(FileMainUrl, TEXT("file:///c:/assistant/embed.html")));
			TestTrue(TEXT("LowerCaseDriveInMainUrl"),
				IsMainPageUrl(TEXT("file:///c:/assistant/embed.html"), TEXT("file:///C:/assistant/embed.html")));
			TestTrue(TEXT("SchemeCase"), IsMainPageUrl(FileMainUrl, TEXT("FILE:///C:/assistant/embed.html")));
		});
	});

	Describe(TEXT("IsAgentSelectionAllowed"), [this]() -> void
	{
		It(TEXT("Allows only the assistant's own pages to select an agent"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://assistant.example/embed-view/assistant/");
			TestTrue(
				TEXT("Inside"),
				IsAgentSelectionAllowed(&Config, TEXT("https://assistant.example/embed-view/assistant/unreal-engine")));
			TestFalse(
				TEXT("OtherSite"), IsAgentSelectionAllowed(&Config, TEXT("https://elsewhere.example/embed-view/assistant/")));
			TestFalse(
				TEXT("OtherDirectory"),
				IsAgentSelectionAllowed(&Config, TEXT("https://assistant.example/community/forums")));
			TestFalse(TEXT("Blank"), IsAgentSelectionAllowed(&Config, TEXT("about:blank")));
		});

		It(TEXT("Refuses every page without a configuration"), [this]() -> void
		{
			TestFalse(
				TEXT("NoConfig"),
				IsAgentSelectionAllowed(nullptr, TEXT("https://assistant.example/embed-view/assistant/")));
		});
	});

	Describe(TEXT("GetMainFrameNavigation"), [this]() -> void
	{
		const auto MakeBridgedConfig = []() -> FConfig
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://assistant.example/embed?externalAgent=1");
			SetAgent(Config, TEXT("run-agent"));
			return Config;
		};

		It(TEXT("Allows anything in a panel without the bridge, whatever the URL asks for"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://assistant.example/embed?externalAgent=1");
			TestEqual(
				TEXT("OtherSite"),
				static_cast<int32>(
					GetMainFrameNavigation(Config, TEXT("https://elsewhere.example/"))),
				static_cast<int32>(EMainFrameNavigation::Allow));
		});

		It(TEXT("Allows the whole site when the main page is at its root"), [this, MakeBridgedConfig]() -> void
		{
			const FConfig Config = MakeBridgedConfig();
			TestEqual(
				TEXT("OtherPath"),
				static_cast<int32>(
					GetMainFrameNavigation(Config, TEXT("https://assistant.example/other?x=1#y"))),
				static_cast<int32>(EMainFrameNavigation::Allow));
			TestEqual(
				TEXT("OtherCase"),
				static_cast<int32>(
					GetMainFrameNavigation(Config, TEXT("HTTPS://Assistant.Example/embed"))),
				static_cast<int32>(EMainFrameNavigation::Allow));
			TestEqual(
				TEXT("Blank"),
				static_cast<int32>(GetMainFrameNavigation(Config, TEXT("about:blank"))),
				static_cast<int32>(EMainFrameNavigation::Allow));
		});

		It(TEXT("Sends a web link to another site to the user's browser"),
			[this, MakeBridgedConfig]() -> void
		{
			const FConfig Config = MakeBridgedConfig();
			for (const TCHAR* Url : {
					TEXT("https://elsewhere.example/"),
					TEXT("http://assistant.example/embed"),
					TEXT("https://assistant.example:8443/embed"),
					TEXT("https://assistant.example@elsewhere.example/"),
					TEXT("https://assistant.example.elsewhere.example/"),
					TEXT("mailto:someone@example.com")})
			{
				TestEqual(
					Url, static_cast<int32>(GetMainFrameNavigation(Config, Url)),
					static_cast<int32>(EMainFrameNavigation::OpenInSystemBrowser));
			}
		});

		It(TEXT("Allows only the main page's directory on its site"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("https://assistant.example/embed-view/assistant/?externalAgent=1");
			SetAgent(Config, TEXT("run-agent"));
			for (const TCHAR* Url : {
					TEXT("https://assistant.example/embed-view/assistant/unreal-engine/conversation/1"),
					TEXT("https://assistant.example/embed-view/assistant"),
					TEXT("https://assistant.example/embed-view/assistant?externalAgent=1")})
			{
				TestEqual(
					Url, static_cast<int32>(GetMainFrameNavigation(Config, Url)),
					static_cast<int32>(EMainFrameNavigation::Allow));
			}
			for (const TCHAR* Url : {
					TEXT("https://assistant.example/embed-view/documentation/page"),
					TEXT("https://assistant.example/embed-view/assistant-other/"),
					TEXT("https://assistant.example/EMBED-VIEW/assistant/"),
					TEXT("https://assistant.example/EMBED-VIEW/ASSISTANT"),
					TEXT("https://assistant.example/community/forums"),
					TEXT("https://assistant.example/community/embed-view/assistant/page"),
					TEXT("https://assistant.example/embed-view/assistant/..%2F..%2Fcommunity/page"),
					TEXT("https://assistant.example/embed-view/assistant/..%5c..%5ccommunity/page"),
					TEXT("https://assistant.example/embed-view/assistant/%2E%2E/community/page")})
			{
				TestEqual(
					Url, static_cast<int32>(GetMainFrameNavigation(Config, Url)),
					static_cast<int32>(EMainFrameNavigation::OpenInSystemBrowser));
			}
		});

		It(TEXT("Applies the directory rule to an http main page"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("http://localhost:4200/embed-view/assistant/?externalAgent=1");
			SetAgent(Config, TEXT("run-agent"));
			TestEqual(
				TEXT("Inside"),
				static_cast<int32>(GetMainFrameNavigation(
					Config, TEXT("http://localhost:4200/embed-view/assistant/unreal-engine"))),
				static_cast<int32>(EMainFrameNavigation::Allow));
			TestEqual(
				TEXT("Outside"),
				static_cast<int32>(GetMainFrameNavigation(
					Config, TEXT("http://localhost:4200/embed-view/documentation/page"))),
				static_cast<int32>(EMainFrameNavigation::OpenInSystemBrowser));
		});

		It(TEXT("Allows the default assistant route and opens community links externally"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = FConfig::DefaultMainUrl + TEXT("?externalAgent=1");
			SetAgent(Config, TEXT("run-agent"));
			TestEqual(
				TEXT("Assistant"),
				static_cast<int32>(GetMainFrameNavigation(
					Config, TEXT("https://dev.epicgames.com/embed-view/assistant/unreal-engine?externalAgent=1"))),
				static_cast<int32>(EMainFrameNavigation::Allow));
			TestEqual(
				TEXT("Community"),
				static_cast<int32>(GetMainFrameNavigation(
					Config, TEXT("https://dev.epicgames.com/community/"))),
				static_cast<int32>(EMainFrameNavigation::OpenInSystemBrowser));
		});

		It(TEXT("Gives a local file no bridge, and matches only its own page"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("file:///C:/assistant/embed.html?externalAgent=1");
			SetAgent(Config, TEXT("run-agent"));
			TestFalse(TEXT("Bridge"), IsAgentProcessHostEnabled(Config));
			TestTrue(
				TEXT("MainPage"),
				IsMainPageUrl(Config.MainUrl, TEXT("file:///C:/assistant/embed.html#chat")));
			TestFalse(
				TEXT("OtherFile"), IsMainPageUrl(Config.MainUrl, TEXT("file:///C:/Downloads/page.html")));
		});

		It(TEXT("Gives a local file with a host no bridge, and matches only its own page"), [this]() -> void
		{
			FConfig Config;
			Config.MainUrl = TEXT("file://localhost/C:/assistant/embed.html?externalAgent=1");
			SetAgent(Config, TEXT("run-agent"));
			TestFalse(TEXT("Bridge"), IsAgentProcessHostEnabled(Config));
			TestTrue(
				TEXT("MainPage"),
				IsMainPageUrl(Config.MainUrl, TEXT("file://localhost/C:/assistant/embed.html#chat")));
			TestFalse(
				TEXT("OtherFile"), IsMainPageUrl(Config.MainUrl, TEXT("file://localhost/C:/Downloads/page.html")));
		});

		It(TEXT("Refuses any other scheme"), [this, MakeBridgedConfig]() -> void
		{
			const FConfig Config = MakeBridgedConfig();
			for (const TCHAR* Url : {
					TEXT("file:///C:/page.html"),
					TEXT("javascript:alert(1)"),
					TEXT("data:text/html,page"),
					TEXT("ms-settings:privacy")})
			{
				TestEqual(
					Url, static_cast<int32>(GetMainFrameNavigation(Config, Url)),
					static_cast<int32>(EMainFrameNavigation::Refuse));
			}
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
