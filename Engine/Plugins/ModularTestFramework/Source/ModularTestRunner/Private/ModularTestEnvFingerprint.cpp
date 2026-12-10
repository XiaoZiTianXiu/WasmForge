// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestEnvFingerprint.h"

#if WITH_MODULAR_TEST_RUNNER

#include "HAL/PlatformProperties.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Crc.h"
#include "Misc/Paths.h"
#include "ModularTestLog.h"
#include "Templates/TypeHash.h"

namespace UE::MTF
{

static FString TruncateValueForLog(const FString& Value)
{
	static constexpr int32 MaxValueChars = 200;

	if (Value.Len() <= MaxValueChars)
	{
		return Value;
	}

	return Value.Left(MaxValueChars) + TEXT("...");
}

static bool ShouldReportSection(const FString& SectionName, TConstArrayView<FString> WatchedSections)
{
	if (SectionName.EndsWith(TEXT("DeveloperSettings")))
	{
		return true;
	}

	return WatchedSections.Contains(SectionName);
}

// Sections the editor rewrites wholesale on save, echoing C++ defaults no config baseline can identify.
// For these, only keys that can change what automation runs against are reported.
static const TArray<FName>* FindWatchedKeysForSection(const FString& SectionName)
{
	static const TMap<FString, TArray<FName>> WatchedSectionKeys = []()
	{
		TMap<FString, TArray<FName>> Map;

		TArray<FName>& PlaySettingsKeys = Map.Add(TEXT("/Script/UnrealEd.LevelEditorPlaySettings"));
		PlaySettingsKeys.Add(FName(TEXT("AdditionalServerGameOptions")));
		PlaySettingsKeys.Add(FName(TEXT("AdditionalServerLaunchParameters")));
		PlaySettingsKeys.Add(FName(TEXT("AdditionalLaunchParameters")));
		PlaySettingsKeys.Add(FName(TEXT("PlayNumberOfClients")));
		PlaySettingsKeys.Add(FName(TEXT("PlayNetMode")));
		PlaySettingsKeys.Add(FName(TEXT("bLaunchSeparateServer")));
		PlaySettingsKeys.Add(FName(TEXT("RunUnderOneProcess")));
		PlaySettingsKeys.Add(FName(TEXT("NetworkEmulationSettings")));
		PlaySettingsKeys.Add(FName(TEXT("ServerMapNameOverride")));
		PlaySettingsKeys.Add(FName(TEXT("ServerPort")));

		return Map;
	}();

	return WatchedSectionKeys.Find(SectionName);
}

static bool BaselineHasNonEmptyValue(const FConfigSection* BaselineSection, const FName Key)
{
	if (BaselineSection == nullptr)
	{
		return false;
	}

	TArray<FConfigValue> BaselineValues;
	BaselineSection->MultiFind(Key, BaselineValues);

	for (const FConfigValue& BaselineValue : BaselineValues)
	{
		if (!BaselineValue.GetValue().IsEmpty())
		{
			return true;
		}
	}

	return false;
}

static bool BaselineContainsValue(const FConfigSection* BaselineSection, const FName Key, const FString& Value)
{
	if (BaselineSection == nullptr)
	{
		return false;
	}

	TArray<FConfigValue> BaselineValues;
	BaselineSection->MultiFind(Key, BaselineValues);

	// Case-insensitive so the editor re-serializing a section (true -> True) does not read as a developer change.
	for (const FConfigValue& BaselineValue : BaselineValues)
	{
		if (BaselineValue.GetValue().Equals(Value, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}

	return false;
}

TArray<FString> BuildConfigFingerprintLines(const FConfigFile& UserConfig, const FConfigFile* BaselineConfig, TConstArrayView<FString> WatchedSections)
{
	TArray<FString> Lines;

	for (const TPair<FString, FConfigSection>& Section : UserConfig)
	{
		if (!ShouldReportSection(Section.Key, WatchedSections))
		{
			continue;
		}

		const FConfigSection* BaselineSection = BaselineConfig != nullptr ? BaselineConfig->FindSection(Section.Key) : nullptr;
		const TArray<FName>* WatchedKeys = FindWatchedKeysForSection(Section.Key);

		for (const TPair<FName, FConfigValue>& Pair : Section.Value)
		{
			if (WatchedKeys != nullptr && !WatchedKeys->Contains(Pair.Key))
			{
				continue;
			}

			const FString Value = Pair.Value.GetValue();

			// An empty value only matters when it clears a non-empty default.
			if (WatchedKeys != nullptr && Value.IsEmpty() && !BaselineHasNonEmptyValue(BaselineSection, Pair.Key))
			{
				continue;
			}

			if (BaselineContainsValue(BaselineSection, Pair.Key, Value))
			{
				continue;
			}

			Lines.Add(FString::Printf(TEXT("[%s] %s=%s"), *Section.Key, *Pair.Key.ToString(), *TruncateValueForLog(Value)));
		}
	}

	return Lines;
}

static TArray<FString> GetWatchedUserConfigSections()
{
	TArray<FString> Sections;
	Sections.Add(TEXT("/Script/UnrealEd.LevelEditorPlaySettings"));
	Sections.Add(TEXT("/Script/Engine.AutomationTestSettings"));
	Sections.Add(TEXT("/Script/ModularTestFramework.MTFTimeoutSettings"));
	Sections.Add(TEXT("ModularTest"));
	Sections.Add(TEXT("ConsoleVariables"));

	TArray<FString> Configured;
	if (GConfig != nullptr && GConfig->GetArray(TEXT("ModularTest"), TEXT("FingerprintUserConfigSections"), Configured, GEngineIni) > 0)
	{
		Sections.Append(Configured);
	}

	return Sections;
}

static FConfigFile BuildUserSettingsBaseline()
{
	FConfigFile Baseline;

	// Combine (not Read) strips the +/- array prefixes so baseline key names match the user layer's.
	const FString BasePath = FPaths::Combine(FPaths::EngineConfigDir(), TEXT("BaseEditorPerProjectUserSettings.ini"));
	if (FPaths::FileExists(BasePath))
	{
		Baseline.Combine(BasePath);
	}

	const FString ProjectDefaultPath = FPaths::Combine(FPaths::SourceConfigDir(), TEXT("DefaultEditorPerProjectUserSettings.ini"));
	if (FPaths::FileExists(ProjectDefaultPath))
	{
		Baseline.Combine(ProjectDefaultPath);
	}

	return Baseline;
}

static void AppendUserConfigOverrideLines(const TCHAR* FileLabel, const FString& IniPath, const FConfigFile* BaselineConfig, TConstArrayView<FString> WatchedSections, TArray<FString>& OutLines)
{
	if (IniPath.IsEmpty() || !FPaths::FileExists(IniPath))
	{
		return;
	}

	FConfigFile UserConfig;
	UserConfig.Read(IniPath);

	for (const FString& Line : BuildConfigFingerprintLines(UserConfig, BaselineConfig, WatchedSections))
	{
		OutLines.Add(FString::Printf(TEXT("%s %s"), FileLabel, *Line));
	}
}

static void AppendStartupCVarOverrideLines(TArray<FString>& OutLines)
{
	const FString ConsoleVariablesPath = FPaths::Combine(FPaths::EngineDir(), TEXT("Config"), TEXT("ConsoleVariables.ini"));

	if (!FPaths::FileExists(ConsoleVariablesPath))
	{
		return;
	}

	FConfigFile CVarConfig;
	CVarConfig.Read(ConsoleVariablesPath);

	const FString PlatformName = FPlatformProperties::IniPlatformName();
	const FString SectionNames[] = { TEXT("Startup"), FString::Printf(TEXT("Startup_%s"), *PlatformName) };

	for (const FString& SectionName : SectionNames)
	{
		const FConfigSection* Section = CVarConfig.FindSection(SectionName);

		if (Section == nullptr)
		{
			continue;
		}

		for (const TPair<FName, FConfigValue>& Pair : *Section)
		{
			OutLines.Add(FString::Printf(TEXT("ConsoleVariables.ini [%s] %s=%s"), *SectionName, *Pair.Key.ToString(), *TruncateValueForLog(Pair.Value.GetValue())));
		}
	}
}

void LogEnvironmentFingerprint()
{
	const TArray<FString> WatchedSections = GetWatchedUserConfigSections();

	const FConfigFile UserSettingsBaseline = BuildUserSettingsBaseline();

	TArray<FString> OverrideLines;
	AppendUserConfigOverrideLines(TEXT("EditorPerProjectUserSettings"), GEditorPerProjectIni, &UserSettingsBaseline, WatchedSections, OverrideLines);
	AppendUserConfigOverrideLines(TEXT("Engine"), GEngineIni, nullptr, WatchedSections, OverrideLines);
	AppendStartupCVarOverrideLines(OverrideLines);

	// Sorted so two runs' logs diff line-by-line and identical override sets digest identically regardless of file order.
	OverrideLines.Sort();

	for (const FString& Line : OverrideLines)
	{
		UE_LOGF(LogModularTest, Display, "[EnvFingerprint] %ls", *Line);
	}

	if (OverrideLines.IsEmpty())
	{
		UE_LOGF(LogModularTest, Display, "[EnvFingerprint] No machine-local overrides in watched user config sections or ConsoleVariables.ini");
	}

	uint32 Digest = 0;
	for (const FString& Line : OverrideLines)
	{
		Digest = HashCombine(Digest, FCrc::StrCrc32(*Line));
	}

	UE_LOGF(LogModularTest, Display, "[EnvFingerprint] Digest %08X (%d override lines)", Digest, OverrideLines.Num());
}

} // namespace UE::MTF

#endif // WITH_MODULAR_TEST_RUNNER
