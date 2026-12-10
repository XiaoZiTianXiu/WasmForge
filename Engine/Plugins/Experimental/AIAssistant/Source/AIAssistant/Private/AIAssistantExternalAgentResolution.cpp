// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantExternalAgentResolution.h"

#include "Containers/Array.h"

#include "AIAssistantExternalAgentMode.h"

namespace UE::AIAssistant
{
	FConfig ResolveExternalAgent(FConfig Config, const TOptional<FExternalAgentLaunch>& SettingsAgent)
	{
		if (!Config.Agent.IsSet() && SettingsAgent.IsSet())
		{
			FAgentConfig Agent;
			Agent.Command = SettingsAgent->Command;
			Agent.Arguments = SettingsAgent->Arguments;
			Config.Agent = MoveTemp(Agent);
		}
		// Pages boot from the editor's agent report, so main_url carries no mode parameter, not even
		// one written into the configuration by hand.
		Config.MainUrl = RemoveExternalAgentModeUrlParameter(Config.MainUrl);
		return Config;
	}

	FString RemoveExternalAgentModeUrlParameter(const FString& Url)
	{
		FString BeforeFragment = Url;
		FString Fragment;
		int32 FragmentIndex = INDEX_NONE;
		if (Url.FindChar(TEXT('#'), FragmentIndex))
		{
			BeforeFragment = Url.Left(FragmentIndex);
			Fragment = Url.RightChop(FragmentIndex);
		}
		FString Path = BeforeFragment;
		FString Query;
		(void)BeforeFragment.Split(TEXT("?"), &Path, &Query);

		TArray<FString> Parts;
		Query.ParseIntoArray(Parts, TEXT("&"));
		// Match each name as the page decodes it, so an encoded spelling is removed too.
		const int32 Removed = Parts.RemoveAll([](const FString& Part) -> bool
		{
			FString Name = Part;
			(void)Part.Split(TEXT("="), &Name, nullptr);
			return IsExternalAgentModeRequested(TEXT("?") + Name + TEXT("=1"));
		});
		if (Removed == 0)
		{
			return Url;
		}
		return Parts.IsEmpty()
			? Path + Fragment
			: Path + TEXT("?") + FString::Join(Parts, TEXT("&")) + Fragment;
	}
}
