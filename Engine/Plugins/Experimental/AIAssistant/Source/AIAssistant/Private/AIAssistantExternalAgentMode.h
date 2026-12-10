// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"

namespace UE::AIAssistant
{
	struct FConfig;

	extern const FString ExternalAgentModeUrlParameter;

	// Parameter presence enables the mode except for "0" and case-insensitive "false".
	// Keep this contract aligned with the page's isExternalAgentModeRequested function. The
	// editor removes the parameter from main_url and no longer decides the mode from it.
	bool IsExternalAgentModeRequested(const FString& MainUrl);

	// Returns whether the panel runs an agent: when the configuration file or the settings name
	// one and main_url can use agents. The mode parameter plays no part, so a page cannot change the
	// mode by what it loads.
	bool IsAgentProcessHostEnabled(const FConfig& Config);

	// Returns whether a main_url's pages may drive agents: they come over TLS, or over HTTP from this
	// machine. Anyone who can change a page in transit or on shared storage could otherwise run the
	// agent, so file URLs cannot.
	bool CanMainUrlUseAgents(const FString& MainUrl);

	enum class EMainFrameNavigation : uint8
	{
		// Load the URL in the panel.
		Allow,
		// Keep the panel where it is and open the URL in the user's browser.
		OpenInSystemBrowser,
		// Keep the panel where it is and do nothing else.
		Refuse,
	};

	// The agent bridge answers only the assistant's own pages, so a bridged panel must stay
	// inside the directory of its main page on the configured origin. Allow about:blank, launch
	// other HTTP(S) and mailto links in the system browser, and reject other schemes. Unbridged
	// panels retain their navigation policy. Pass the configuration of the bridge the panel runs
	// now, not the one it loaded with, because the panel can switch agents in place.
	EMainFrameNavigation GetMainFrameNavigation(const FConfig& Config, const FString& Url);

	// Whether Url is one of the assistant's own pages: inside the main page's directory on its site,
	// or the main page itself outside the web.
	bool IsMainPageUrl(const FString& MainUrl, const FString& Url);

	// Whether the page at PageUrl may select the panel's agent: it is one of the assistant's own
	// pages under Config's main_url. Any other page the panel shows could otherwise move it to an
	// external agent, whose process bridge the page would then drive. False without a configuration.
	bool IsAgentSelectionAllowed(const FConfig* Config, const FString& PageUrl);
}
