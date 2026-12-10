// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AgentPluginToolset/AgentPluginToolsetSettings.h"

#include "ISettingsModule.h"
#include "Misc/Paths.h"
#include "Framework/Application/SlateApplication.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAgentPluginDirectorySettings.h"

namespace UE::AgentPluginToolsetEditor::Private
{
	class FModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override
		{
			UAgentPluginToolsetSettings* Settings = GetMutableDefault<UAgentPluginToolsetSettings>();
			Settings->ApplySettings();

			// building a Slate widget in an app with no Slate (headless editor) would crash, so skip the rest in that case
			if (!FSlateApplication::IsInitialized())
			{
				return;
			}

			SettingsContainerName = Settings->GetContainerName();
			SettingsCategoryName = Settings->GetCategoryName();
			SettingsSectionName = Settings->GetSectionName();
			SettingsWidget = SNew(SBox).MinDesiredHeight(480.0f)[SNew(UE::AgentPluginToolset::SAgentPluginDirectorySettings).AgentPluginDirectories(Settings->GetAgentPluginDirectoryPaths()).BrowseStartDirectory(FPaths::RootDir()).OnAgentPluginDirectoriesChanged_Lambda([Settings](const TArray<FString>& Directories) { Settings->SetAgentPluginDirectoryPaths(Directories); })];
			FModuleManager::LoadModuleChecked<ISettingsModule>(TEXT("Settings")).RegisterSettings(SettingsContainerName, SettingsCategoryName, SettingsSectionName, Settings->GetSectionText(), Settings->GetSectionDescription(), SettingsWidget.ToSharedRef());
		}

		virtual void ShutdownModule() override
		{
			if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>(TEXT("Settings")))
			{
				SettingsModule->UnregisterSettings(SettingsContainerName, SettingsCategoryName, SettingsSectionName);
			}
			SettingsWidget.Reset();
		}

	private:
		FName SettingsContainerName;
		FName SettingsCategoryName;
		FName SettingsSectionName;
		TSharedPtr<SWidget> SettingsWidget;
	};
}

IMPLEMENT_MODULE(UE::AgentPluginToolsetEditor::Private::FModule, AgentPluginToolsetEditor)
