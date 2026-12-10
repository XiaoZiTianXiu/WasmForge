// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

#include "AIAssistantTestFlags.h"
#include "AIAssistantToolset.h"
#include "AIAssistantToolAccessPreference.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* const DefaultToolAccessPreferenceKey = TEXT("DefaultToolAccessPreference");

	// TestEqual on a bare enum reports only "the two values are not equal", because the enum
	// models no ToString(). Comparing wire strings instead makes a failure name the mode that
	// was actually loaded.
	FString PreferenceName(EAIAssistantToolAccessPreference Preference)
	{
		return UE::AIAssistant::LexToString(Preference);
	}

	// Loads DefaultToolAccessPreference out of a config file the test owns rather than the
	// user's own EditorPerProjectUserSettings.ini, so the run neither depends on nor dirties
	// a real ini, and puts the settings default object back as it was found on the way out.
	//
	// StartingMode is what the settings object holds going into the load. Cases that expect a
	// mode from the config pass a StartingMode the config value does not name, so a pass
	// proves the load wrote the property instead of reading a field that already happened to
	// hold the expected value.
	struct FScopedConfiguredToolAccessPreference
	{
		// Loads a config file whose only entry is DefaultToolAccessPreference=ConfigValue.
		FScopedConfiguredToolAccessPreference(
			EAIAssistantToolAccessPreference StartingMode, const TCHAR* ConfigValue) :
			Settings(GetMutableDefault<UAIAssistantContextUser>()),
			SavedMode(Settings->DefaultToolAccessPreference)
		{
			Settings->DefaultToolAccessPreference = StartingMode;
			LoadFrom(ConfigValue);
		}

		// Loads a config file that carries no entry for the property at all.
		explicit FScopedConfiguredToolAccessPreference(
			EAIAssistantToolAccessPreference StartingMode) :
			Settings(GetMutableDefault<UAIAssistantContextUser>()),
			SavedMode(Settings->DefaultToolAccessPreference)
		{
			Settings->DefaultToolAccessPreference = StartingMode;
			LoadFrom(nullptr);
		}

		// A copy would restore the saved mode a second time on destruction, clobbering
		// whatever ran in between.
		FScopedConfiguredToolAccessPreference(
			const FScopedConfiguredToolAccessPreference&) = delete;
		FScopedConfiguredToolAccessPreference& operator=(
			const FScopedConfiguredToolAccessPreference&) = delete;

		~FScopedConfiguredToolAccessPreference()
		{
			Settings->DefaultToolAccessPreference = SavedMode;
		}

		EAIAssistantToolAccessPreference LoadedMode() const
		{
			return Settings->DefaultToolAccessPreference;
		}

	private:
		// A null ConfigValue writes no entry, which is how the absent-entry case is set up.
		void LoadFrom(const TCHAR* ConfigValue)
		{
			FConfigFile ConfigFile;
			if (ConfigValue)
			{
				FString ConfigSection;
				Settings->OverrideConfigSection(ConfigSection);
				ConfigFile.SetString(*ConfigSection, DefaultToolAccessPreferenceKey, ConfigValue);
			}

			// LoadConfig reads the override synchronously, so the local file outliving the
			// call is not required.
			UObject::FLoadConfigParams Params;
			Params.OverrideFile_NoThreadSafety = &ConfigFile;
			Settings->LoadConfig(Params);
		}

		UAIAssistantContextUser* const Settings;
		const EAIAssistantToolAccessPreference SavedMode;
	};
}

BEGIN_DEFINE_SPEC(FAIAssistantUserSettingsTest,
	"AIAssistant.Assistant.UserSettings", AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantUserSettingsTest)

void FAIAssistantUserSettingsTest::Define()
{
	It(TEXT("should file its settings page under editor preferences, not project settings"),
		[this]
		{
			// The permission mode is the user's own, so its page has to sit beside the other
			// per-user assistant settings. UDeveloperSettings derives the container from the
			// class's config name, so a change away from EditorPerProjectUserSettings would
			// silently move this page into Project Settings.
			const UAIAssistantContextUser* Settings = GetDefault<UAIAssistantContextUser>();
			if (!TestNotNull(TEXT("Settings"), Settings) || !Settings) return;

			(void)TestEqual(
				TEXT("ContainerName"), Settings->GetContainerName(), FName(TEXT("Editor")));
			(void)TestEqual(
				TEXT("CategoryName"), Settings->GetCategoryName(), FName(TEXT("General")));
		});

	It(TEXT("should read the default tool access preference from the config file"), [this]
		{
			const FScopedConfiguredToolAccessPreference Configured(
				EAIAssistantToolAccessPreference::None, TEXT("Read"));

			(void)TestEqual(
				TEXT("DefaultToolAccessPreference"),
				PreferenceName(Configured.LoadedMode()),
				PreferenceName(EAIAssistantToolAccessPreference::Read));
		});

	It(TEXT("should read every tool access preference name the config file can name"), [this]
		{
			// The config file stores the enumerator name, not the UMETA display name, so a
			// rename of a member is a silent config-compatibility break.
			const TPair<const TCHAR*, EAIAssistantToolAccessPreference> Cases[] =
			{
				{TEXT("None"), EAIAssistantToolAccessPreference::None},
				{TEXT("Read"), EAIAssistantToolAccessPreference::Read},
				{TEXT("Write"), EAIAssistantToolAccessPreference::Write},
				{TEXT("Execute"), EAIAssistantToolAccessPreference::Execute},
				{TEXT("Auto"), EAIAssistantToolAccessPreference::Auto},
			};

			for (const auto& Case : Cases)
			{
				const EAIAssistantToolAccessPreference StartingMode =
					Case.Value == EAIAssistantToolAccessPreference::None
						? EAIAssistantToolAccessPreference::Execute
						: EAIAssistantToolAccessPreference::None;

				const FScopedConfiguredToolAccessPreference Configured(StartingMode, Case.Key);
				(void)TestEqual(
					Case.Key, PreferenceName(Configured.LoadedMode()),
					PreferenceName(Case.Value));
			}
		});

	It(TEXT("should keep the mode it already had when the config carries no entry"), [this]
		{
			// This is the path of a user who never touched the setting, and the reason the
			// member initializer in the header is the shipped default rather than a
			// formality: an absent entry leaves the property alone, it does not reset it.
			const FScopedConfiguredToolAccessPreference Configured(
				EAIAssistantToolAccessPreference::Read);

			(void)TestEqual(
				TEXT("DefaultToolAccessPreference"),
				PreferenceName(Configured.LoadedMode()),
				PreferenceName(EAIAssistantToolAccessPreference::Read));
		});

	It(TEXT("should keep the mode it already had when the config names no known mode"), [this]
		{
			// The config path does not fail closed the way an unrecognized wire value does:
			// an unparseable name leaves the property at whatever it held, which for a user
			// who never touched it is the member initializer in the header, not None.
			// LoadConfig is what makes the typo visible, so the error it logs is the contract
			// here and is expected rather than incidental.
			AddExpectedErrorPlain(
				TEXT("import failed for DefaultToolAccessPreference"),
				EAutomationExpectedErrorFlags::Contains);

			const FScopedConfiguredToolAccessPreference Configured(
				EAIAssistantToolAccessPreference::Write, TEXT("not-a-real-mode"));

			(void)TestEqual(
				TEXT("DefaultToolAccessPreference"),
				PreferenceName(Configured.LoadedMode()),
				PreferenceName(EAIAssistantToolAccessPreference::Write));
		});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
