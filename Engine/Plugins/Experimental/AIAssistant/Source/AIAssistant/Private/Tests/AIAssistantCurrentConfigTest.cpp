// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopedTemporaryDirectory.h"
#include "Templates/Function.h"

#include "AIAssistantConfig.h"
#include "AIAssistantCurrentConfig.h"
#include "AIAssistantExternalAgentMode.h"
#include "AIAssistantExternalAgentResolution.h"
#include "AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

// Creates a fake editor.ini file.
class FEditorIniFile
{
public:
	FEditorIniFile(bool bEnableAssistant)
	{
		if (!Directory.IsValid())
		{
			return;
		}

		Filename = FPaths::Combine(Directory.GetPath(), TEXT("Editor.ini"));
		if (!FFileHelper::SaveStringToFile(
			FString::Printf(
				TEXT(
					"[AIAssistant]\n"
					"bIsEnabled = %s\n"),
				bEnableAssistant ? TEXT("true") : TEXT("false")),
			*Filename)) {
			Filename.Empty();
		}
	}

	void With(FAutomationSpecBase& Test, const TFunction<void(const FString&)>& Function) {
		if (Test.TestTrue(TEXT("Created editor ini file"), !Filename.IsEmpty())) {
			Function(Filename);
		}
	}

private:
	UE::FScopedTemporaryDirectory Directory;
	FString Filename;
};

BEGIN_DEFINE_SPEC(AIAssistantCurrentConfig, "AIAssistant.Assistant.CurrentConfig",
	AIAssistantTest::Flags)
END_DEFINE_SPEC(AIAssistantCurrentConfig)

void AIAssistantCurrentConfig::Define()
{
	Describe(TEXT("Load"), [this]
		{
			It(TEXT("Should load the configuration"), [this]
				{
					// Load resolves the agent, which can change main_url.
					const FConfig ExpectedConfig = ResolveExternalAgent(FConfig::Load(), {});
					FCurrentConfig CurrentConfig;
					auto LoadedConfig = CurrentConfig.Load();
					if (!TestTrue(TEXT("Config is loaded"), LoadedConfig.IsValid())) return;
					(void)TestEqual(TEXT("Config matches expected"),
						LoadedConfig->ToJson(), ExpectedConfig.ToJson());
				});

			It(TEXT("Should reload the configuration"), [this]
				{
					FCurrentConfig CurrentConfig;
					auto LoadedConfig = CurrentConfig.Load();
					if (!TestTrue(TEXT("Config is loaded"), LoadedConfig.IsValid())) return;
					const auto InitialMainUrl = LoadedConfig->MainUrl;
					// Mutate the configuration, this should *not* be performed outside of this test.
					const_cast<FConfig*>(LoadedConfig.Get())->MainUrl = TEXT("https://test-assistant");

					auto ReloadedConfig = CurrentConfig.Load();
					if (!ReloadedConfig) return;
					(void)TestNotEqual(TEXT("Reloaded config should be a different instance"),
						LoadedConfig, ReloadedConfig);
					(void)TestNotEqual(TEXT("Reloaded config should differ"),
						LoadedConfig->ToJson(), ReloadedConfig->ToJson());
					(void)TestEqual(TEXT("Reloaded config should have the original config value"),
						ReloadedConfig->MainUrl, InitialMainUrl);
				});

			// Which branch runs depends on whether this machine has a configuration file with an agent.
			It(TEXT("Should ask the settings for an agent only when the configuration file names none"), [this]
				{
					const FConfig FileConfig = FConfig::Load();
					int32 Calls = 0;
					FCurrentConfig::FConstructorArgs Args;
					Args.FindApprovedExternalAgent = [&Calls]() -> TOptional<FExternalAgentLaunch>
					{
						++Calls;
						return FExternalAgentLaunch{TEXT("/settings/agent"), {TEXT("acp")}};
					};
					FCurrentConfig CurrentConfig(Args);
					const TSharedPtr<const FConfig> LoadedConfig = CurrentConfig.Load();
					if (!TestTrue(TEXT("Config is loaded"), LoadedConfig.IsValid()))
					{
						return;
					}
					const FString ExpectedCommand = FileConfig.Agent.IsSet() ? FileConfig.Agent->Command : TEXT("/settings/agent");
					TestEqual(TEXT("Calls"), Calls, FileConfig.Agent.IsSet() ? 0 : 1);
					TestEqual(TEXT("Agent"), LoadedConfig->Agent.IsSet() ? LoadedConfig->Agent->Command : FString(), ExpectedCommand);
					TestFalse(TEXT("Mode parameter"), IsExternalAgentModeRequested(LoadedConfig->MainUrl));
				});
		});

	Describe(TEXT("GetOrLoad"), [this]
		{
			It(TEXT("Should load the configuration"), [this]
				{
					// Load resolves the agent, which can change main_url.
					const FConfig ExpectedConfig = ResolveExternalAgent(FConfig::Load(), {});
					FCurrentConfig CurrentConfig;
					auto LoadedConfig = CurrentConfig.GetOrLoad();
					if (!TestTrue(TEXT("Config is loaded"), LoadedConfig.IsValid())) return;
					(void)TestEqual(TEXT("Config matches expected"),
						LoadedConfig->ToJson(), ExpectedConfig.ToJson());
				});

			It(TEXT("Should return the currently loaded configuration"), [this]
				{
					FCurrentConfig CurrentConfig;
					auto LoadedConfig = CurrentConfig.GetOrLoad();
					if (!TestTrue(TEXT("Config is loaded"), LoadedConfig.IsValid())) return;
					auto Config = CurrentConfig.GetOrLoad();
					(void)TestEqual(TEXT("Config instance should not change"),
						Config, LoadedConfig);
				});
		});

	Describe(TEXT("GetLoadedExternalAgent"), [this]
		{
			It(TEXT("Should report no agent before the first load"), [this]
				{
					FCurrentConfig::FConstructorArgs Args;
					Args.FindApprovedExternalAgent = []() -> TOptional<FExternalAgentLaunch>
					{
						return FExternalAgentLaunch{TEXT("/settings/agent"), {TEXT("acp")}};
					};
					const FCurrentConfig CurrentConfig(Args);

					TestFalse(TEXT("Agent is set"), CurrentConfig.GetLoadedExternalAgent().IsSet());
				});

			It(TEXT("Should report the agent the last load resolved"), [this]
				{
					const FConfig FileConfig = FConfig::Load();
					FCurrentConfig::FConstructorArgs Args;
					Args.FindApprovedExternalAgent = []() -> TOptional<FExternalAgentLaunch>
					{
						return FExternalAgentLaunch{TEXT("/settings/agent"), {TEXT("acp")}};
					};
					FCurrentConfig CurrentConfig(Args);
					(void)CurrentConfig.Load();

					const TOptional<FExternalAgentLaunch> Agent = CurrentConfig.GetLoadedExternalAgent();
					if (!TestTrue(TEXT("Agent is set"), Agent.IsSet()))
					{
						return;
					}
					TestEqual(TEXT("Command"), Agent->Command, FileConfig.Agent.IsSet() ? FileConfig.Agent->Command : FString(TEXT("/settings/agent")));
					TestEqual(TEXT("Arguments"), Agent->Arguments, FileConfig.Agent.IsSet() ? FileConfig.Agent->Arguments : TArray<FString>{TEXT("acp")});
				});

			It(TEXT("Should report only the file's agent while the settings agent is not approved"), [this]
				{
					const FConfig FileConfig = FConfig::Load();
					FCurrentConfig::FConstructorArgs Args;
					Args.FindApprovedExternalAgent = []() -> TOptional<FExternalAgentLaunch>
					{
						return {};
					};
					FCurrentConfig CurrentConfig(Args);
					(void)CurrentConfig.Load();

					const TOptional<FExternalAgentLaunch> Agent = CurrentConfig.GetLoadedExternalAgent();
					TestEqual(TEXT("Command"), Agent.IsSet() ? Agent->Command : FString(), FileConfig.Agent.IsSet() ? FileConfig.Agent->Command : FString());
				});
		});

	Describe(TEXT("IsEnabled"), [this]
		{
			It(TEXT("Should return true if enabled in the editor configuration file"), [this]
				{
					FEditorIniFile EditorIniFile(true);
					EditorIniFile.With(
						*this,
						[this](const FString& ConfigIniFilename) -> void {
							FCurrentConfig::FConstructorArgs ConstructorArgs;
							ConstructorArgs.ConfigIniFilename = ConfigIniFilename;
							FCurrentConfig CurrentConfig(ConstructorArgs);
							(void)TestTrue(
								TEXT("Assistant is enabled"), CurrentConfig.IsEnabled());
						});
				});

			It(TEXT("Should return false if disable in the editor configuration file"), [this]
				{
					FEditorIniFile EditorIniFile(false);
					EditorIniFile.With(
						*this,
						[this](const FString& ConfigIniFilename) -> void {
							FCurrentConfig::FConstructorArgs ConstructorArgs;
							ConstructorArgs.ConfigIniFilename = ConfigIniFilename;
							FCurrentConfig CurrentConfig(ConstructorArgs);
							(void)TestFalse(
								TEXT("Assistant is disable"), CurrentConfig.IsEnabled());
						});
				});
		});

	Describe(TEXT("OnPreExit"), [this]
		{
			It(TEXT("Should default to the application OnPreExit delegate"), [this]
				{
					FCurrentConfig CurrentConfig;
					(void)TestEqual(
						TEXT("OnPreExit"),
						&CurrentConfig.OnPreExit(),
						&FCoreDelegates::OnPreExit);
				});
			
			It(TEXT("Should be overridable"), [this]
				{
					FSimpleMulticastDelegate OnTest;
					FCurrentConfig::FConstructorArgs ConstructorArgs;
					ConstructorArgs.OnPreExit = &OnTest;
					FCurrentConfig CurrentConfig(ConstructorArgs);
					(void)TestEqual(TEXT("OnPreExit"), &CurrentConfig.OnPreExit(), &OnTest);
				});
		});

	Describe(TEXT("IsExiting"), [this]
		{
			It(TEXT("Should default to false"), [this]
				{
					FCurrentConfig CurrentConfig;
					(void)TestFalse(TEXT("IsExiting"), CurrentConfig.IsExiting());
				});

			It(TEXT("Should be true after OnPreExit event"), [this]
				{
					FSimpleMulticastDelegate OnTest;
					FCurrentConfig::FConstructorArgs ConstructorArgs;
					ConstructorArgs.OnPreExit = &OnTest;
					FCurrentConfig CurrentConfig(ConstructorArgs);
					OnTest.Broadcast();
					(void)TestTrue(TEXT("IsExiting"), CurrentConfig.IsExiting());
				});
		});
}

#endif
