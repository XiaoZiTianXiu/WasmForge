// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreBranchExplorerUserSettings.h"
#include "LoreSourceControlModule.h"
#include "CoreGlobals.h"
#include "Misc/ConfigCacheIni.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LoreBranchExplorerUserSettings)

void ULoreBranchExplorerUserSettings::LoadSettings(const FString& InProjectId)
{
	if (FLoreSourceControlModule::Get().OnConfigurationSettingChanged().IsBound()) // Externally managed.
	{
		const FString ConfigFilePath = GetConfigFilePath(InProjectId);
		if (!ConfigFilePath.IsEmpty() && FPaths::FileExists(ConfigFilePath))
		{
			LoadConfig(nullptr /*ConfigClass*/, *ConfigFilePath);
		}
	}
	else
	{
		LoadConfig(nullptr /*ConfigClass*/, *GEditorPerProjectIni);
	}
}

void ULoreBranchExplorerUserSettings::SaveSettings(const FString& InProjectId)
{
	if (FLoreSourceControlModule::Get().OnConfigurationSettingChanged().IsBound()) // Externally managed.
	{
		const FString ConfigFilePath = GetConfigFilePath(InProjectId);
		if (!ConfigFilePath.IsEmpty())
		{
			if (FConfigFile* ConfigFile = GConfig->FindConfigFile(ConfigFilePath))
			{
				ConfigFile->NoSave = false;
			}
			else
			{
				GConfig->AddNewBranch(ConfigFilePath);
			}
			SaveConfig(CPF_Config, *ConfigFilePath, GConfig, /*bAllowCopyValues=*/false);
		}
	}
	else
	{
		SaveConfig(CPF_Config, *GEditorPerProjectIni, GConfig, /*bAllowCopyValues=*/false);
	}
}

FString ULoreBranchExplorerUserSettings::GetConfigFilePath(const FString& InProjectId) const
{
	if (InProjectId.Len() > 0)
	{
		FString ConfigFilePath = FString::Printf(TEXT("%s%s/%s/%s.ini"), *FPaths::GeneratedConfigDir(), ANSI_TO_TCHAR(FPlatformProperties::PlatformName()), TEXT("VK_Projects"), *InProjectId);
		FPaths::MakeStandardFilename(ConfigFilePath);
		return ConfigFilePath;
	}

	return FString();
}
