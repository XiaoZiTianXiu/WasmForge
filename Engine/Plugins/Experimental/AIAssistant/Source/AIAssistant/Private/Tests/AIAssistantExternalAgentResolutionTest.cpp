// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"

#include "AIAssistantConfig.h"
#include "AIAssistantCurrentConfig.h"
#include "AIAssistantExternalAgentMode.h"
#include "AIAssistantExternalAgentResolution.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

BEGIN_DEFINE_SPEC(FAIAssistantExternalAgentResolutionTest,
	"AIAssistant.Assistant.ExternalAgentResolution",
	AIAssistantTest::Flags)

	static FConfig MakeConfig(const FString& MainUrl, const TCHAR* AgentCommand = nullptr)
	{
		FConfig Config;
		Config.MainUrl = MainUrl;
		if (AgentCommand)
		{
			Config.Agent.Emplace().Command = AgentCommand;
		}
		return Config;
	}

	static FString DescribeAgent(const FConfig& Config)
	{
		return Config.Agent.IsSet()
			? Config.Agent->Command + TEXT(" [") + FString::Join(Config.Agent->Arguments, TEXT(", ")) + TEXT("]")
			: TEXT("unset");
	}

	const FExternalAgentLaunch SettingsAgent{TEXT("C:/bin/opencode.exe"), {TEXT("acp")}};
END_DEFINE_SPEC(FAIAssistantExternalAgentResolutionTest)

void FAIAssistantExternalAgentResolutionTest::Define()
{
	Describe(TEXT("ResolveExternalAgent"), [this]() -> void
	{
		It(TEXT("Uses the agent a file names and removes its mode parameter"), [this]() -> void
		{
			const FConfig Config = ResolveExternalAgent(
				MakeConfig(TEXT("https://assistant.example/a/?externalAgent=1"), TEXT("file-agent")), SettingsAgent);
			TestEqual(TEXT("main_url"), Config.MainUrl, TEXT("https://assistant.example/a/"));
			TestEqual(TEXT("Agent"), DescribeAgent(Config), TEXT("file-agent []"));
			TestTrue(TEXT("Bridge"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Uses the agent a file names without adding a mode parameter"), [this]() -> void
		{
			const FConfig Config = ResolveExternalAgent(
				MakeConfig(TEXT("https://assistant.example/a/"), TEXT("file-agent")), SettingsAgent);
			TestEqual(TEXT("main_url"), Config.MainUrl, TEXT("https://assistant.example/a/"));
			TestEqual(TEXT("Agent"), DescribeAgent(Config), TEXT("file-agent []"));
			TestTrue(TEXT("Bridge"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Leaves the mode off for an agent on a main_url that cannot use agents"), [this]() -> void
		{
			const FConfig Config = ResolveExternalAgent(
				MakeConfig(TEXT("http://assistant.example/a/?externalAgent=1"), TEXT("file-agent")), SettingsAgent);
			TestEqual(TEXT("main_url"), Config.MainUrl, TEXT("http://assistant.example/a/"));
			TestFalse(TEXT("Bridge"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Removes the mode parameter when neither the file nor the settings name an agent"), [this]() -> void
		{
			const FConfig Config = ResolveExternalAgent(
				MakeConfig(TEXT("https://assistant.example/a/?externalAgent=1&x=2")), {});
			TestEqual(TEXT("main_url"), Config.MainUrl, TEXT("https://assistant.example/a/?x=2"));
			TestEqual(TEXT("Agent"), DescribeAgent(Config), TEXT("unset"));
		});

		It(TEXT("Runs the settings agent when the file names no agent, keeping the URL"), [this]() -> void
		{
			const FConfig Config = ResolveExternalAgent(MakeConfig(FConfig::DefaultMainUrl), SettingsAgent);
			TestEqual(TEXT("main_url"), Config.MainUrl, FConfig::DefaultMainUrl);
			TestEqual(TEXT("Agent"), DescribeAgent(Config), TEXT("C:/bin/opencode.exe [acp]"));
			TestTrue(TEXT("Bridge"), IsAgentProcessHostEnabled(Config));
		});

		It(TEXT("Removes a file mode parameter that turns the mode off"), [this]() -> void
		{
			const FConfig Config = ResolveExternalAgent(
				MakeConfig(TEXT("https://assistant.example/a/?externalAgent=0")), SettingsAgent);
			TestEqual(TEXT("main_url"), Config.MainUrl, TEXT("https://assistant.example/a/"));
			TestTrue(TEXT("Bridge"), IsAgentProcessHostEnabled(Config));
		});
	});

	Describe(TEXT("RemoveExternalAgentModeUrlParameter"), [this]() -> void
	{
		It(TEXT("Leaves a URL without the parameter unchanged"), [this]() -> void
		{
			for (const TCHAR* Url : {
				TEXT("https://assistant.example/a/"),
				TEXT("https://assistant.example/a/?"),
				TEXT("https://assistant.example/a/?x=1&&y#externalAgent=1"),
				TEXT("https://assistant.example/a/?externalagent=1")})
			{
				TestEqual(Url, RemoveExternalAgentModeUrlParameter(Url), FString(Url));
			}
		});

		It(TEXT("Removes every value, including an encoded name, and keeps the rest"), [this]() -> void
		{
			TestEqual(
				TEXT("Only the parameter"),
				RemoveExternalAgentModeUrlParameter(
					TEXT("https://assistant.example/a/?externalAgent&external%41gent=1#f")),
				FString(TEXT("https://assistant.example/a/#f")));
			TestEqual(
				TEXT("With other parameters"),
				RemoveExternalAgentModeUrlParameter(
					TEXT("https://assistant.example/a/?externalAgent=0&x=1&external%41gent=false#f")),
				FString(TEXT("https://assistant.example/a/?x=1#f")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
