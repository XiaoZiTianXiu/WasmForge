// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantCurrentConfig.h"

#include "AIAssistantConfig.h"
#include "AIAssistantExternalAgentResolution.h"

#include "CoreGlobals.h"
#include "Misc/ConfigCacheIni.h"

namespace UE::AIAssistant
{
	FCurrentConfig::FCurrentConfig(const FConstructorArgs& Args) :
		bIsExiting(false),
		OnPreExitDelegate(Args.OnPreExit ? *Args.OnPreExit : FCoreDelegates::OnPreExit),
		OnPreExitDelegateHandle(
			UE::ToolsetRegistry::FDelegateHandleRaii::Create(
				OnPreExitDelegate,
				OnPreExitDelegate.AddRaw(this, &FCurrentConfig::OnPreExitHandler))),
		FindApprovedExternalAgent(Args.FindApprovedExternalAgent)
	{
		GConfig->GetBool(
			TEXT("AIAssistant"), TEXT("bIsEnabled"), bIsEnabled, Args.ConfigIniFilename);
	}

	TSharedPtr<const FConfig> FCurrentConfig::Load()
	{
		FConfig FileConfig = FConfig::Load();
		TOptional<FExternalAgentLaunch> SettingsAgent;
		if (!FileConfig.Agent.IsSet() && FindApprovedExternalAgent)
		{
			SettingsAgent = FindApprovedExternalAgent();
		}
		TSharedRef<const FConfig> LoadedConfig = MakeShared<const FConfig>(
			ResolveExternalAgent(MoveTemp(FileConfig), SettingsAgent));
		Config = LoadedConfig;
		return LoadedConfig;
	}

	TSharedPtr<const FConfig> FCurrentConfig::GetOrLoad()
	{
		auto LoadedConfig = Config;
		if (LoadedConfig) return LoadedConfig;
		return Load();
	}

	TOptional<FExternalAgentLaunch> FCurrentConfig::GetLoadedExternalAgent() const
	{
		if (!Config.IsValid() || !Config->Agent.IsSet())
		{
			return {};
		}
		return FExternalAgentLaunch{Config->Agent->Command, Config->Agent->Arguments};
	}

	void FCurrentConfig::OnPreExitHandler() { bIsExiting.store(true); }

	FString FindAgentConfigFile()
	{
		const FString Filename = FConfig::FindConfigFile(FConfig::GetDefaultSearchDirectories());
		return !Filename.IsEmpty() && FConfig::Load(Filename).Agent.IsSet() ? Filename : FString();
	}
}
