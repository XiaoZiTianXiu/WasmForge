// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR

#include "AgentPluginToolset.h"
#include "AgentPluginToolset/AgentPluginToolsetSettings.h"
#include "ISettingsCategory.h"
#include "ISettingsContainer.h"
#include "ISettingsModule.h"
#include "ISettingsSection.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AgentPluginToolset::Tests
{
	const auto AgentPluginToolsetSettingsTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAgentPluginToolsetSettingsLocationTest, "AIAssistant.Toolsets.AgentPluginToolset.Settings.Location", UE::AgentPluginToolset::Tests::AgentPluginToolsetSettingsTestFlags)

bool FAgentPluginToolsetSettingsLocationTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UAgentPluginToolsetSettings> Settings(NewObject<UAgentPluginToolsetSettings>());
	TestEqual(TEXT("Container"), Settings->GetContainerName(), FName(TEXT("Editor")));
	TestEqual(TEXT("Category"), Settings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("Section"), Settings->GetSectionName(), FName(TEXT("Agent Plugin Toolset")));
	FString ConfigSection;
	Settings->OverrideConfigSection(ConfigSection);
	TestEqual(TEXT("Config section"), ConfigSection, FString(TEXT("/Script/AgentPluginToolset.AgentPluginToolsetSettings")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAgentPluginToolsetSettingsRegistrationTest, "AIAssistant.Toolsets.AgentPluginToolset.Settings.RegistrationLifetime", UE::AgentPluginToolset::Tests::AgentPluginToolsetSettingsTestFlags)

bool FAgentPluginToolsetSettingsRegistrationTest::RunTest(const FString& Parameters)
{
	const UAgentPluginToolsetSettings* Settings = GetDefault<UAgentPluginToolsetSettings>();
	TestFalse(TEXT("Module owns settings registration"), Settings->SupportsAutoRegistration());
	ISettingsModule& SettingsModule = FModuleManager::LoadModuleChecked<ISettingsModule>(TEXT("Settings"));
	const TSharedPtr<ISettingsContainer> Container = SettingsModule.GetContainer(Settings->GetContainerName());
	if (!TestTrue(TEXT("Settings container exists"), Container.IsValid()))
	{
		return false;
	}
	const TSharedPtr<ISettingsCategory> Category = Container->GetCategory(Settings->GetCategoryName());
	if (!TestTrue(TEXT("Settings category exists"), Category.IsValid()))
	{
		return false;
	}
	const TSharedPtr<ISettingsSection> Section = Category->GetSection(Settings->GetSectionName());
	if (!TestTrue(TEXT("Settings section is registered"), Section.IsValid()))
	{
		return false;
	}
	const TWeakPtr<SWidget> Widget = Section->GetCustomWidget();
	TSharedPtr<SWidget> PinnedWidget = Widget.Pin();
	TestTrue(TEXT("Registered widget is alive"), PinnedWidget.IsValid());
	PinnedWidget.Reset();
	TestTrue(TEXT("Registered widget survives without a viewer"), Widget.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAgentPluginToolsetSettingsApplicationTest, "AIAssistant.Toolsets.AgentPluginToolset.Settings.ApplicationDirectories", UE::AgentPluginToolset::Tests::AgentPluginToolsetSettingsTestFlags)

bool FAgentPluginToolsetSettingsApplicationTest::RunTest(const FString& Parameters)
{
	const TArray<FString> PreviousDirectories = UAgentPluginToolset::GetApplicationAgentPluginDirectories();
	TStrongObjectPtr<UAgentPluginToolsetSettings> Settings(NewObject<UAgentPluginToolsetSettings>());
	const FString AgentPluginDirectory = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("AgentPluginSettings"));
	FDirectoryPath FirstDirectory;
	FirstDirectory.Path = AgentPluginDirectory;
	FDirectoryPath DuplicateDirectory;
	DuplicateDirectory.Path = FString(TEXT("  ")) + AgentPluginDirectory + TEXT("/  ");
	Settings->AgentPluginDirectories = { FirstDirectory, DuplicateDirectory };
	Settings->ApplySettings();

	const TArray<FString> AppliedDirectories = UAgentPluginToolset::GetApplicationAgentPluginDirectories();
	TestEqual(TEXT("Directory count"), AppliedDirectories.Num(), 1);
	if (AppliedDirectories.Num() == 1)
	{
		FString ExpectedDirectory = FPaths::ConvertRelativePathToFull(AgentPluginDirectory);
		FPaths::NormalizeDirectoryName(ExpectedDirectory);
		TestEqual(TEXT("Normalized directory"), AppliedDirectories[0], ExpectedDirectory);
	}

	UAgentPluginToolset::SetApplicationAgentPluginDirectories(PreviousDirectories);
	return true;
}

#endif

#endif
