// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFeatureData.h"
#include "Algo/Accumulate.h"
#include "AssetRegistry/AssetData.h"
#include "Engine/AssetManager.h"
#include "GameFeaturesSubsystem.h"
#include "HAL/FileManager.h"
#include "InstallBundleUtils.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ConfigContext.h"
#include "Misc/ConfigUtilities.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/CoreRedirects.h"
#include "DeviceProfiles/DeviceProfile.h"
#include "DeviceProfiles/DeviceProfileFragment.h"
#include "DeviceProfiles/DeviceProfileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Logging/MessageLog.h"

#if WITH_EDITOR
#include "Settings/EditorExperimentalSettings.h"
#include "WorldPartition/ContentBundle/ContentBundleDescriptor.h"
#include "WorldPartition/ContentBundle/ContentBundlePaths.h"
#include "WorldPartition/DataLayer/ExternalDataLayerAsset.h"
#include "WorldPartition/DataLayer/ExternalDataLayerHelper.h"
#include "GameFeatureAction_AddWorldPartitionContent.h"
#include "GameFeatureAction_AddWPContent.h"
#include "Misc/DataValidation.h"
#include "Engine/Level.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "AssetRegistry/PathTree.h"
#include "Misc/PathViews.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameFeatureData)

#define LOCTEXT_NAMESPACE "GameFeatures"

//@TODO: GameFeaturePluginEnginePush: Editing actions/etc... for auto-activated plugins is a poor user experience;
// the changes won't take effect until the editor is restarted or deactivated/reactivated - should probably bounce
// them for you in pre/post edit change (assuming all actions properly handle unloading...)

#if WITH_EDITORONLY_DATA
void UGameFeatureData::UpdateAssetBundleData()
{
	Super::UpdateAssetBundleData();
	
	for (UGameFeatureAction* Action : Actions)
	{
		if (Action)
		{
			Action->AddAdditionalAssetBundleData(AssetBundleData);
		}
	}
}
#endif // WITH_EDITORONLY_DATA

#if WITH_EDITOR
EDataValidationResult UGameFeatureData::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	int32 EntryIndex = 0;
	for (const UGameFeatureAction* Action : Actions)
	{
		if (Action)
		{
			EDataValidationResult ChildResult = Action->IsDataValid(Context);
			Result = CombineDataValidationResults(Result, ChildResult);
		}
		else
		{
			Result = EDataValidationResult::Invalid;
			Context.AddError(FText::Format(LOCTEXT("ActionEntryIsNull", "Null entry at index {0} in Actions"), FText::AsNumber(EntryIndex)));
		}

		++EntryIndex;
	}

	return Result;
}
#endif

static TAutoConsoleVariable<bool> CVarAllowRuntimeDeviceProfiles(
	TEXT("GameFeaturePlugin.AllowRuntimeDeviceProfiles"),
	true,
	TEXT("Allow game feature plugins to generate device profiles from config based on existing parents"),
	ECVF_Default);

namespace GameFeatureData
{
#if WITH_EDITOR
	class FScopeGlobalCoreRedirectAdded
	{
	public:
		FScopeGlobalCoreRedirectAdded(const FString& PluginName, const FString& PluginConfigFilename)
		{
			if (!IsRunningCookCommandlet())
			{
				return;
			}

			FCoreRedirects::FGlobalCoreRedirectAddedEvent* Event = FCoreRedirects::GetOnGlobalCoreRedirectAdded();
			if (!Event)
			{
				return;
			}

			OnGlobalCoreRedirectAddedHandle = Event->AddLambda([&PluginName, &PluginConfigFilename](const FCoreRedirect& CoreRedirect)
				{
					UE_LOGF(LogGameFeatures, Warning, "Plugin %ls added global core redirect defined in file %ls (%ls -> %ls). This will trigger useless recooks.",
						*PluginName, *PluginConfigFilename, *CoreRedirect.OldName.ToString(), *CoreRedirect.NewName.ToString());
				});
		}

		~FScopeGlobalCoreRedirectAdded()
		{
			if (OnGlobalCoreRedirectAddedHandle.IsValid())
			{
				FCoreRedirects::GetOnGlobalCoreRedirectAdded()->Remove(OnGlobalCoreRedirectAddedHandle);
			}
		}

	private:
		FDelegateHandle OnGlobalCoreRedirectAddedHandle;
	};
#else // #if WITH_EDITOR
	class FScopeGlobalCoreRedirectAdded
	{
	public:
		FScopeGlobalCoreRedirectAdded(const FString& PluginName, const FString& PluginConfigFilename) {}
		~FScopeGlobalCoreRedirectAdded(){}
	};
#endif // #if WITH_EDITOR
}

// either show an editor warning, or just write to log for non-editor
// NOTE: For tirst checkin, it will just log a warning, then once we have settled, we can checkin
// more in-your-face behavior
static void ProcessDeprecation(const FString& File)
{
	if (!IsInGameThread())
	{
		AsyncTask(ENamedThreads::GameThread, [File]() { ProcessDeprecation(File); });
		return;
	}

	FFormatNamedArguments Arguments;
	Arguments.Add(TEXT("File"), FText::FromString(File));
	FText Msg = FText::Format(LOCTEXT("DeprecatedGFPConfig", "Found a deprecated, old-style, GFP config file '{File}'. Rename if to the new Default<PluginName>.ini style, and MAKE SURE to add + tokens before array properties (like other ini files would have). In the future, this file will not be loaded."), Arguments);

	//if (GIsEditor)
	//{
	//	static TSet<FString> AlreadyWarnedKeys;

	//	FString AbsPath = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*File);

	//	FMessageLog EditorErrors("EditorErrors");
	//	TSharedRef<FTokenizedMessage> Message = EditorErrors.Message(EMessageSeverity::Warning);
	//	if (File.EndsWith(TEXT(".ini")))
	//	{
	//		Message->AddToken(FURLToken::Create(FString::Printf(TEXT("file://%s"), *AbsPath), LOCTEXT("DeprecatedGFPConfig_URLCLick", "Click to open file")));
	//	}
	//	Message->AddToken(FTextToken::Create(Msg));
	//	EditorErrors.Notify();
	//}

	UE_LOGF(LogConfig, Warning, "%ls", *Msg.ToString());
	//	ensureAlwaysMsgf(false, TEXT("%s"), *Msg.ToString());
}

void UGameFeatureData::InitializeBasePluginIniFile(const FString& PluginInstalledFilename)
{
	const FString PluginName = FPaths::GetBaseFilename(PluginInstalledFilename);

	static bool bUseNewDynamicLayers = IConsoleManager::Get().FindConsoleVariable(TEXT("ini.UseNewDynamicLayers"))->GetInt() != 0;
	bool bIncludePluginNameInBranchName = true;

	// UE_DEPRECATED(5.8, "Handle old-style named GFP .ini files - keeping for a bit to tell licensees, as well as any straggling merges of streams into Main")
	// (Using the UE_DEPRECATED tag above just so we can find this later to delete the whole block)
	// This old path will be removed. See ProcessDeprecation() has the error messaging
	{
		const FString PluginConfigDir = FPaths::GetPath(PluginInstalledFilename) / TEXT("Config/");
		const FString EngineConfigDir = FPaths::EngineConfigDir();

		const bool bIsBaseIniName = false;
		const bool bForceReloadFromDisk = false;
		const bool bWriteDestIni = false;

		// This will be the generated path including platform
		FString PluginConfigFilename = GConfig->GetConfigFilename(*PluginName);

		// Try the deprecated path first that doesn't include the Default prefix
		FConfigFile& PluginConfig = GConfig->Add(PluginConfigFilename, FConfigFile());
		if (FConfigCacheIni::LoadExternalIniFile(PluginConfig, *PluginName, *EngineConfigDir, *PluginConfigDir, bIsBaseIniName, nullptr, bForceReloadFromDisk, bWriteDestIni))
		{
			ProcessDeprecation(PluginConfigFilename);

			// register this plugin, so the ConfigContext.Load, and future loads, know about it
			if (bUseNewDynamicLayers)
			{
				TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
				FConfigCacheIni::RegisterPlugin(*Plugin->GetName(), Plugin->GetBaseDir(), Plugin->GetExtensionBaseDirs(), DynamicLayerPriority::GameFeature, bIncludePluginNameInBranchName);
			}

			GameFeatureData::FScopeGlobalCoreRedirectAdded ScopeWarnOnDlcAddingGlobalCoreRedirect(PluginName, PluginConfigFilename);

			FCoreRedirects::ReadRedirectsFromIni(PluginConfigFilename);
			ReloadConfigs(PluginConfig);

			return;
		}

		// remove the branch so we don't dirty it up with empty branches
		GConfig->Remove(PluginConfigFilename);
	}

	if (bUseNewDynamicLayers)
	{
		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);

		// attempt to load config branch named for the plugin

		UE_LOGF(LogGameFeatures, Verbose, "Loading GameFeature base plugin hierarchy for %ls", *PluginName);

		// register this plugin, so the ConfigContext.Load, and future loads, know about it
		FConfigCacheIni::RegisterPlugin(*Plugin->GetName(), Plugin->GetBaseDir(), Plugin->GetExtensionBaseDirs(), DynamicLayerPriority::GameFeature, bIncludePluginNameInBranchName);

		// load the plugin inis and track the modified sections
		FConfigContext Context = FConfigContext::ReadIntoGConfig();
		FString PluginConfigFilename;
		Context.ConfigFileTag = *Plugin->GetName();
		Context.Load(*PluginName, PluginConfigFilename);

		FConfigFile* PluginConfig = GConfig->Find(PluginConfigFilename);
		if (PluginConfig)
		{
			ReloadConfigs(*PluginConfig);
		}

		GameFeatureData::FScopeGlobalCoreRedirectAdded ScopeWarnOnDlcAddingGlobalCoreRedirect(PluginName, PluginConfigFilename);

		// @todo move this into ReloadObjectsFromModifiedConfigSections?
		FCoreRedirects::ReadRedirectsFromIni(PluginConfigFilename);

		return;
	}
	
	{
		// Now use old method to load the plugin hierarchy without the registering plugin stuff above
		FString PluginConfigFilename = GConfig->GetConfigFilename(*PluginName);
		FConfigFile& PluginConfig = GConfig->Add(PluginConfigFilename, FConfigFile());
		FConfigContext Context = FConfigContext::ReadIntoPluginFile(PluginConfig, *FPaths::GetPath(PluginInstalledFilename),
				IPluginManager::Get().FindPluginFromPath(PluginName)->GetExtensionBaseDirs());

		if (!Context.Load(*PluginName))
		{
			// Nothing to add, remove from map
			GConfig->Remove(PluginConfigFilename);
		}
		else
		{
			GameFeatureData::FScopeGlobalCoreRedirectAdded ScopeWarnOnDlcAddingGlobalCoreRedirect(PluginName, PluginConfigFilename);
			FCoreRedirects::ReadRedirectsFromIni(PluginConfigFilename);
			ReloadConfigs(PluginConfig);
		}
	}
}

void UGameFeatureData::InitializeHierarchicalPluginIniFiles(const FString& PluginInstalledFilename)
{
	static bool bUseNewDynamicLayers = IConsoleManager::Get().FindConsoleVariable(TEXT("ini.UseNewDynamicLayers"))->GetInt() != 0;
	if (bUseNewDynamicLayers)
	{
		const FName PluginName = *FPaths::GetBaseFilename(PluginInstalledFilename);
		//TSharedPtr<IPlugin> PluginSystemPlugin = IPluginManager::Get().FindPlugin(PluginName);
		//	checkf(FPaths::GetPath(PluginInstalledStandardFilename) == PluginSystemPlugin->GetBaseDir(), TEXT("Expected plugin system to have matching BaseDir to GFD plugin"));

		UE_LOGF(LogGameFeatures, Verbose, "Loading GameFeature config modification for %ls", *PluginName.ToString());
		
		UE::DynamicConfig::PerformDynamicConfig(PluginName, [PluginName](FConfigModificationTracker* ChangeTracker)
			{
				// set which sections to track for cvars, with their priority
				ChangeTracker->CVars.Add(TEXT("PluginCVars_LowPriority")).CVarPriority = (int)ECVF_SetByPluginLowPriority;
				ChangeTracker->CVars.Add(TEXT("PluginCVars_HighPriority")).CVarPriority = (int)ECVF_SetByPluginHighPriority;

#if !UE_BUILD_SHIPPING
				// track the loaded files so we can log potential filenames below in the ensure
				ChangeTracker->bTrackLoadedFiles = true;
#endif

				// apply plugin modifications from this plugin to the everything
				FConfigCacheIni::AddPluginToAllBranches(PluginName, ChangeTracker);

#if !UE_BUILD_SHIPPING
				for (const TPair<FName, TSet<FString>>& Pair : ChangeTracker->ModifiedSectionsPerBranch)
				{
					ensureAlwaysMsgf(!Pair.Value.Contains(TEXT("ConsoleVariables")) && !Pair.Value.Contains(TEXT("ConsoleVariables_HighPriority")),
						TEXT("GameFeaturePlugins .ini files should no longer use [ConsoleVariables] or [ConsoleVariables_HighPriority] sections. Instead, use [PluginCVars_LowPriority] and [PluginCVars_HighPriority]. The old naming is in one or more of: '%s'."),
						*FString::Join(ChangeTracker->LoadedFiles, TEXT(", ")));
				}
#endif
			});
		UE::DynamicConfig::PerformDynamicConfig(PluginName, [PluginName](FConfigModificationTracker* ChangeTracker)
			{
				{
					// Hotfixes still use [ConsoleVariables], not PluginCVars_Low/HighPriority - since these are set at Hotfix priority, 
					// we use the HF style naming
					ChangeTracker->CVars.Add(TEXT("ConsoleVariables")).CVarPriority = (int)ECVF_SetByHotfix;

					// give hotfix a chance to run at that point
#define HOTFIX_BRANCH(Ini) UE::DynamicConfig::HotfixPluginForBranch.Broadcast(PluginName, #Ini, ChangeTracker);
					ENUMERATE_KNOWN_INI_FILES(HOTFIX_BRANCH);
#undef HOTFIX_BRANCH
				}
			});


		return;
	}

	UDeviceProfileManager& DeviceProfileManager = UDeviceProfileManager::Get();
	FString PlatformName = FPlatformProperties::IniPlatformName();

#if ALLOW_OTHER_PLATFORM_CONFIG
	const UDeviceProfile* PreviewDeviceProfile = DeviceProfileManager.GetPreviewDeviceProfile();
	if (PreviewDeviceProfile)
	{
		PlatformName = PreviewDeviceProfile->ConfigPlatform.IsEmpty() ? PreviewDeviceProfile->DeviceType : PreviewDeviceProfile->ConfigPlatform;
	}
#endif

	FString PluginInstalledStandardFilename = PluginInstalledFilename;
	if (!FPaths::IsRelative(PluginInstalledStandardFilename))
	{
		FPaths::MakeStandardFilename(PluginInstalledStandardFilename);
	}

	const FString PluginName = FPaths::GetBaseFilename(PluginInstalledStandardFilename);
	const FString PlatformExtensionDir = FPaths::ProjectPlatformExtensionDir(*PlatformName);
	const FString EngineConfigDir = FPaths::EngineConfigDir();
	const FString PluginConfigDir = FPaths::GetPath(PluginInstalledStandardFilename) / TEXT("Config/");
	const FString PluginPlatformConfigDir = FPaths::Combine(PluginConfigDir, PlatformName);
	const FString PluginPlatformExtensionDir = FPaths::GetPath(PluginInstalledStandardFilename).Replace(*FPaths::ProjectDir(), *PlatformExtensionDir) / TEXT("Config");

	// We're going to test a lot of paths, so only do it if some config actually exists
	if (!FPaths::DirectoryExists(PluginConfigDir) && !FPaths::DirectoryExists(PluginPlatformConfigDir) && !FPaths::DirectoryExists(PluginPlatformExtensionDir))
	{
		return;
	}

	const bool bIsBaseIniName = false;
	const bool bForceReloadFromDisk = false;
	const bool bWriteDestIni = false;
	const bool bCreateDeviceProfiles = CVarAllowRuntimeDeviceProfiles->GetBool();

	struct FIniLoadingParams
	{
		FIniLoadingParams(const FString& InName, bool bInUsePlatformDir = false, bool bInCreateDeviceProfiles = false)
			: Name(InName), bUsePlatformDir(bInUsePlatformDir), bCreateDeviceProfiles(bInCreateDeviceProfiles)
		{}

		FString Name;
		bool bUsePlatformDir;
		bool bCreateDeviceProfiles;
	};

	// Engine.ini and DeviceProfiles.ini will also support platform extensions
	TArray<FIniLoadingParams> IniFilesToLoad = { FIniLoadingParams(TEXT("Input")),
		FIniLoadingParams(TEXT("Game")), FIniLoadingParams(TEXT("Game"), true),
		FIniLoadingParams(TEXT("Engine")), FIniLoadingParams(TEXT("Engine"), true),
#if UE_EDITOR
		FIniLoadingParams(TEXT("Editor")),
#endif
		FIniLoadingParams(TEXT("DeviceProfiles"), false, bCreateDeviceProfiles),
		FIniLoadingParams(TEXT("DeviceProfiles"), true, bCreateDeviceProfiles)
	};

	// Create overridden device profiles for each matching rule in config
	auto InsertRuntimeDeviceProfilesIntoConfig = [&](FConfigFile& PluginConfig, const FConfigFile& ExistingConfig)
	{
		TMap<FString, FConfigSection> ConfigSectionsToAdd;

		TArray<FString> ResultingProfiles;

		for (auto& Section : AsConst(PluginConfig))
		{
			FString RuleName, ParentClass;
			if (Section.Key.Split(TEXT(" "), &RuleName, &ParentClass))
			{
				// Early reject anything that's not handled in here
				const bool bIsRuntimeDeviceProfileRule = (ParentClass == "RuntimeDeviceProfileRule");
				const bool bIsDeviceProfileFragment = (ParentClass == UDeviceProfileFragment::StaticClass()->GetName());
				if (!(bIsRuntimeDeviceProfileRule || bIsDeviceProfileFragment))
				{
					continue;
				}

				// Check the existing config because at this point in time it has already been hotfixed from the base empty config
				// Those CVars are also always without a +-. prefix because they're the result of the hotfix applied to the empty config.
				// @todo: we cannot use hotfixes to remove CVars because HF happens way before GFPs have a chance to load.
				// The hotfix process is destructive and doesn't leave us an opportunity to read the hotfix delta when loading GFPs.
				TArray<FConfigValue> HotfixCVars;
				if (const FConfigSection* HotfixSection = ExistingConfig.FindSection(Section.Key))
				{
					HotfixSection->MultiFind("CVars", HotfixCVars);
				}

				// Extract key-value pairs for CVars and FragmentIncludes, keeping the +-. prefix
				TMultiMap<FName, FConfigValue> PluginCVars;
				TMultiMap<FName, FConfigValue> FragmentIncludes;
				for (const auto& Entry : Section.Value)
				{
					const FString& EntryKey = Entry.Key.ToString();
					if (EntryKey.RightChop(1).StartsWith("CVars"))
					{
						PluginCVars.Add(Entry.Key, Entry.Value);
					}
					else if (EntryKey.RightChop(1).StartsWith("FragmentIncludes"))
					{
						FragmentIncludes.Add(Entry.Key, Entry.Value);
					}
				}

				// Check if a CVar should be either included, or removed for a new hotfix value
				auto ShouldKeepCVar = [&HotfixCVars](const FString& Key, FString& Value) -> bool
				{
					for (const FConfigValue& HotfixCVarData : HotfixCVars)
					{
						FString HotfixCVarKey, HotfixCVarValue;
						if (HotfixCVarData.GetValue().Split(TEXT("="), &HotfixCVarKey, &HotfixCVarValue) && HotfixCVarKey == Key && HotfixCVarValue != Value)
						{
							Value = HotfixCVarValue;
							return false;
						}
					}
					return true;
				};

				// Process new runtime device profile
				if (bIsRuntimeDeviceProfileRule)
				{
					UE_LOGF(LogGameFeatures, Log, "Game feature '%ls' found runtime device profile rule %ls", *PluginName, *RuleName);

					// Extract metadata
					const FConfigValue* ParentProfileName = Section.Value.Find("ParentProfileName");
					const FConfigValue* ProfileSuffix = Section.Value.Find("ProfileSuffix");

					if (ParentProfileName && ProfileSuffix)
					{
						// We need to load all candidate device profiles here or else we won't be able to create a child for them
						TArray<FString> LoadableProfileNames = DeviceProfileManager.GetLoadableProfileNames(*PlatformName);
						for (const FString& ProfileName : LoadableProfileNames)
						{
							DeviceProfileManager.FindProfile(ProfileName, true, *PlatformName);
						}

						for (const UDeviceProfile* Profile : DeviceProfileManager.Profiles)
						{
							// Check if one of the parents for this profile is the one this rule applies to
							bool bProfileHasCompatibleParent = false;
							const UDeviceProfile* CurrentProfile = Profile;
							do
							{
								bProfileHasCompatibleParent = CurrentProfile->GetName() == ParentProfileName->GetValue();
								CurrentProfile = CurrentProfile->GetParentProfile();
							} while (!bProfileHasCompatibleParent && CurrentProfile != nullptr);

							// Create the config for a runtime profile
							if (bProfileHasCompatibleParent && !Profile->GetName().EndsWith(ProfileSuffix->GetValue()))
							{
								// Ignore duplicates: only the first match in a given config file will be accepted
								const FString FinalProfileName = Profile->GetName() + ProfileSuffix->GetValue();
								if (ResultingProfiles.Contains(FinalProfileName))
								{
									UE_LOGF(LogGameFeatures, Log, "Ignoring profile %ls that has already been overriden as %ls", *Profile->GetName(), *FinalProfileName);
									continue;
								}

								FConfigSection RuntimeProfile;
								RuntimeProfile.Add("DeviceType", PlatformName);
								RuntimeProfile.Add("BaseProfileName", FConfigValue(Profile->GetName()));

								UE_LOGF(LogGameFeatures, Log, "Creating override for base profile %ls", *Profile->GetName());

								// Inject the parent's matched fragments into the config, if any
								if (Profile->GetName().Contains("MatchedFragments"))
								{
									FString MatchingRulesSectionName = Profile->GetName() + TEXT(" ") + UDeviceProfile::StaticClass()->GetName();
									FString MatchingRulesArrayName = TEXT("MatchingRules");
									TArray<FString> MatchingRulesArray;

#if ALLOW_OTHER_PLATFORM_CONFIG
									FConfigCacheIni* PlatformConfigSystem = FConfigCacheIni::ForPlatform(*PlatformName);
#else
									FConfigCacheIni* PlatformConfigSystem = GConfig;
#endif

									PlatformConfigSystem->GetArray(*MatchingRulesSectionName, *MatchingRulesArrayName, MatchingRulesArray, GDeviceProfilesIni);
									UE_LOGF(LogGameFeatures, Log, "Found %d fragment matching rules", MatchingRulesArray.Num());

									for (const FString& Rule : MatchingRulesArray)
									{
										RuntimeProfile.Add("+MatchingRules", FConfigValue(Rule));
									}
								}

								// Add fragment includes
								for (const auto& FragmentInclude : FragmentIncludes)
								{
									RuntimeProfile.Add(FragmentInclude.Key, FConfigValue(FragmentInclude.Value.GetValue()));
								}

								// Add direct CVars
								for (const auto& CVar : PluginCVars)
								{
									FString CVarKey, CVarValue;
									if (CVar.Value.GetValue().Split(TEXT("="), &CVarKey, &CVarValue) && ShouldKeepCVar(CVarKey, CVarValue))
									{
										UE_LOGF(LogGameFeatures, Log, " Found CVar: %ls=%ls", *CVarKey, *CVarValue);
										RuntimeProfile.Add(CVar.Key, FConfigValue(CVarKey + "=" + CVarValue));
									}
								}

								// Add hotfix CVars
								for (const auto& CVar : HotfixCVars)
								{
									FString CVarKey, CVarValue;
									if (CVar.GetValue().Split(TEXT("="), &CVarKey, &CVarValue) && !PluginCVars.Contains(FName(*CVarKey)))
									{
										UE_LOGF(LogGameFeatures, Log, " Added CVar: %ls=%ls", *CVarKey, *CVarValue);
										RuntimeProfile.Add("+CVars", FConfigValue(CVarKey + "=" + CVarValue));
									}
								}

								ConfigSectionsToAdd.Add(FinalProfileName + TEXT(" ") + UDeviceProfile::StaticClass()->GetName(), RuntimeProfile);
								ResultingProfiles.Add(FinalProfileName);
							}
						}
					}
					else
					{
						UE_LOGF(LogGameFeatures, Warning, "Game feature '%ls' has invalid runtime device profile with parent %ls, suffix %ls, %d CVars, %d fragments",
							*PluginName, ParentProfileName ? *ParentProfileName->GetValue() : TEXT("null"), ProfileSuffix ? *ProfileSuffix->GetValue() : TEXT("null"),
							FragmentIncludes.Num(), PluginCVars.Num());
					}
				}

				// Hotfix device profile fragments
				else if (bIsDeviceProfileFragment)
				{
					UE_LOGF(LogGameFeatures, Log, "Game feature '%ls' found device profile fragment %ls", *PluginName, *RuleName);

					if (HotfixCVars.Num() > 0)
					{
						// Update existing CVars
						for (const auto& CVar : PluginCVars)
						{
							FString PluginCVarKey, PluginCVarValue;
							if (CVar.Value.GetValue().Split(TEXT("="), &PluginCVarKey, &PluginCVarValue) && !ShouldKeepCVar(PluginCVarKey, PluginCVarValue))
							{
								UE_LOGF(LogGameFeatures, Log, " Removed CVar: %ls", *CVar.Value.GetValue());
								PluginConfig.RemoveFromSection(*Section.Key, CVar.Key, CVar.Value.GetValue());
							}
							else
							{
								UE_LOGF(LogGameFeatures, Log, " Kept CVar: %ls=%ls", *PluginCVarKey, *PluginCVarValue);
							}
						}

						// Add new hotfix CVars
						for (const auto& CVar : HotfixCVars)
						{
							FString HotfixCVarKey, HotfixCVarValue;
							if (CVar.GetValue().Split(TEXT("="), &HotfixCVarKey, &HotfixCVarValue) && !PluginCVars.Contains(FName(*HotfixCVarKey)))
							{
								UE_LOGF(LogGameFeatures, Log, " Added CVar: %ls=%ls", *HotfixCVarKey, *HotfixCVarValue);
								PluginConfig.AddToSection(*Section.Key, "+CVars", HotfixCVarKey + "=" + HotfixCVarValue);
							}
						}
					}
				}
			}
		}

		PluginConfig.Append(ConfigSectionsToAdd);
	};

	// Create device profiles for this plugin from config
	auto LoadDeviceProfilesFromConfig = [&](const FConfigFile& Config)
	{
		for (TPair<const FString&, const FConfigSection&> Section : Config)
		{
			FString ProfileName;
			FString ParentClass;
			if (Section.Key.Split(TEXT(" "), &ProfileName, &ParentClass) && ParentClass == UDeviceProfile::StaticClass()->GetName())
			{
				const FConfigValue* DeviceType = Section.Value.Find("DeviceType");
				if (DeviceType)
				{
					UE_LOGF(LogGameFeatures, Log, "Game feature '%ls' adding new device profile %ls", *PluginName, *ProfileName);
					DeviceProfileManager.CreateProfile(ProfileName, DeviceType->GetValue(), FString(), *PlatformName);
				}
			}
		}
	};

	// @todo: Likely we need to track the diffs this config caused and/or store versions/layers in order to unwind settings during unloading/deactivation
	for (const FIniLoadingParams& Ini : IniFilesToLoad)
	{
		const FString PluginIniName = Ini.bUsePlatformDir ? (PlatformName + PluginName + Ini.Name) : PluginName + Ini.Name;

		FString ConfigDirectory;
		if (Ini.bUsePlatformDir)
		{
			// We'll look first in the platform extension directory, then in the plugin's platform directory
			if (FPaths::FileExists(FPaths::Combine(PluginPlatformExtensionDir, PluginIniName + ".ini")))
			{
				ConfigDirectory = PluginPlatformExtensionDir;
			}
			else
			{
				ConfigDirectory = PluginPlatformConfigDir;
			}
		}
		else
		{
			ConfigDirectory = PluginConfigDir;
		}
		ConfigDirectory += TEXT("/");

		// @note: Loading the INI in this manner in order to have a record of relevant sections that were changed so that affected objects can be reloaded. By virtue of how
		// this is parsed (standalone instead of being treated as a combined diff), the actual data within the sections will likely be incorrect. As an example, users adding
		// to an array with the "+" syntax will have the "+" incorrectly embedded inside the data in the temp FConfigFile. It's properly handled in the Combine() below where the
		// actual INI changes are computed.
		FConfigFile Config;
		if (FConfigCacheIni::LoadExternalIniFile(Config, *PluginIniName, *EngineConfigDir, *ConfigDirectory, bIsBaseIniName, nullptr, bForceReloadFromDisk, bWriteDestIni) && (Config.Num() > 0))
		{
			UE_LOGF(LogGameFeatures, Log, "Game feature '%ls' loaded config file %ls", *PluginName, *PluginIniName);

			// Need to get the in-memory config filename, the on disk one is likely not up to date
			FString IniFile = GConfig->GetConfigFilename(*Ini.Name);

			// Ensure we push new device profile config to the appropriate config branch - GConfig could be Windows while we're previewing a console
			FConfigFile* ExistingConfig = nullptr;
#if ALLOW_OTHER_PLATFORM_CONFIG
			if (Ini.bCreateDeviceProfiles && Ini.bUsePlatformDir && !FPlatformProperties::RequiresCookedData())
			{
				FConfigCacheIni* PlatformConfigSystem = FConfigCacheIni::ForPlatform(*PlatformName);
				ExistingConfig = PlatformConfigSystem->FindConfigFile(GDeviceProfilesIni);
			}
#endif

			if (ExistingConfig == nullptr)
			{
				ExistingConfig = GConfig->FindConfigFile(IniFile);
			}

			if (ExistingConfig)
			{
				if (Ini.bCreateDeviceProfiles)
				{
					InsertRuntimeDeviceProfilesIntoConfig(Config, *ExistingConfig);
				}

				FString ConfigAsString;
				Config.WriteToString(ConfigAsString, PluginIniName);

				// @todo: Might want to consider modifying the engine level's API here to allow for a combination that yields affected
				// sections and/or optionally just does the reload itself. This route is less efficient than it needs to be, resulting in parsing twice, 
				// once above and once in the Combine() call. Using Combine() here specifically so that special INI syntax (+, ., etc.) is parsed correctly.
				const FString PluginIniPath = FString::Printf(TEXT("%s%s.ini"), *ConfigDirectory, *PluginIniName);
				ExistingConfig->CombineFromBuffer(ConfigAsString, PluginIniPath);

				FConfigFile::OverrideFromCommandline(ExistingConfig, Ini.Name);

				if (Ini.bCreateDeviceProfiles)
				{
					LoadDeviceProfilesFromConfig(Config);
				}
				else
				{
					ReloadConfigs(Config);
				}
			}
		}
	}
}

void UGameFeatureData::InitializeHierarchicalPluginIniFiles(const TArrayView<FString>& PluginInstalledFilenames)
{
	static bool bUseNewDynamicLayers = IConsoleManager::Get().FindConsoleVariable(TEXT("ini.UseNewDynamicLayers"))->GetInt() != 0;
	if (bUseNewDynamicLayers)
	{
		TArray<FName> PluginNames;
		PluginNames.Reserve(PluginInstalledFilenames.Num());
		for (const FString& PluginInstalledFilename : PluginInstalledFilenames)
		{
			PluginNames.Emplace(*FPaths::GetBaseFilename(PluginInstalledFilename));
		}

#if !NO_LOGGING
		if (UE_GET_LOG_VERBOSITY(LogGameFeatures) >= ELogVerbosity::Verbose)
		{
			FString PluginList = FString::Printf(TEXT("[%s]"), *Algo::Accumulate(PluginInstalledFilenames, FString(), [](FString InResult, const FString& InName)
			{
				InResult = InResult.IsEmpty() ? InName : InResult + "," + InName;
				return InResult;
			}));
			UE_LOGF(LogGameFeatures, Verbose, "Loading GameFeature config modification for %ls", *PluginList);
		}
#endif

		UE::DynamicConfig::PerformDynamicConfig("InitializeHierarchicalPluginIniFiles", [&PluginNames](FConfigModificationTracker* ChangeTracker)
			{
				// set which sections to track for cvars, with their priority
				ChangeTracker->CVars.Add(TEXT("PluginCVars_LowPriority")).CVarPriority = (int)ECVF_SetByPluginLowPriority;
				ChangeTracker->CVars.Add(TEXT("PluginCVars_HighPriority")).CVarPriority = (int)ECVF_SetByPluginHighPriority;

#if !UE_BUILD_SHIPPING
				// track the loaded files so we can log potential filenames below in the ensure
				ChangeTracker->bTrackLoadedFiles = true;
#endif

				// apply plugin modifications from this plugin to the everything
				FConfigCacheIni::AddMultiplePluginsToAllBranches(PluginNames, ChangeTracker);

#if !UE_BUILD_SHIPPING
				for (const TPair<FName, TSet<FString>>& Pair : ChangeTracker->ModifiedSectionsPerBranch)
				{
					ensureAlwaysMsgf(!Pair.Value.Contains(TEXT("ConsoleVariables")) && !Pair.Value.Contains(TEXT("ConsoleVariables_HighPriority")),
						TEXT("GameFeaturePlugins .ini files should no longer use [ConsoleVariables] or [ConsoleVariables_HighPriority] sections. Instead, use [PluginCVars_LowPriority] and [PluginCVars_HighPriority]. The old naming is in one or more of: '%s'."),
						*FString::Join(ChangeTracker->LoadedFiles, TEXT(", ")));
				}
#endif
			});

		UE::DynamicConfig::PerformDynamicConfig("InitializeHierarchicalPluginIniFiles", [&PluginNames](FConfigModificationTracker* ChangeTracker)
			{
				{
					// Hotfixes still use [ConsoleVariables], not PluginCVars_Low/HighPriority - since these are set at Hotfix priority, 
					// we use the HF style naming
					ChangeTracker->CVars.Add(TEXT("ConsoleVariables")).CVarPriority = (int)ECVF_SetByHotfix;

					for (const FName PluginName : PluginNames)
					{
						// give hotfix a chance to run at that point
#define HOTFIX_BRANCH(Ini) UE::DynamicConfig::HotfixPluginForBranch.Broadcast(PluginName, #Ini, ChangeTracker);
						ENUMERATE_KNOWN_INI_FILES(HOTFIX_BRANCH);
#undef HOTFIX_BRANCH
					}
				}
			});
	}
	else
	{
		for (const FString& PluginInstalledFilename : PluginInstalledFilenames)
		{
			InitializeHierarchicalPluginIniFiles(PluginInstalledFilename);
		}
	}
}

void UGameFeatureData::ReloadConfigs(FConfigFile& PluginConfig)
{
	// Reload configs so objects get the changes
	for (const auto& ConfigEntry : AsConst(PluginConfig))
	{
		// Skip out if someone put a config section in the INI without any actual data
		if (ConfigEntry.Value.Num() == 0)
		{
			continue;
		}

		const FString& SectionName = ConfigEntry.Key;

		// @todo: This entire overarching process is very similar in its goals as that of UOnlineHotfixManager::HotfixIniFile.
		// Could consider a combined refactor of the hotfix manager, the base config cache system, etc. to expose an easier way to support this pattern

		// INI files might be handling per-object config items, so need to handle them specifically
		const int32 PerObjConfigDelimIdx = SectionName.Find(" ");
		if (PerObjConfigDelimIdx != INDEX_NONE)
		{
			const FString ObjectName = SectionName.Left(PerObjConfigDelimIdx);
			const FString ClassName = SectionName.Mid(PerObjConfigDelimIdx + 1);

			// Try to find the class specified by the per-object config
			UClass* ObjClass = UClass::TryFindTypeSlow<UClass>(*ClassName, EFindFirstObjectOptions::NativeFirst | EFindFirstObjectOptions::EnsureIfAmbiguous);
			if (ObjClass)
			{
				// Now try to actually find the object it's referencing specifically and update it
				// @note: Choosing not to warn on not finding it for now, as Fortnite has transient uses instantiated at run-time (might not be constructed yet)
				UObject* PerObjConfigObj = StaticFindFirstObject(ObjClass, *ObjectName, EFindFirstObjectOptions::ExactClass, ELogVerbosity::Warning, TEXT("UGameFeatureData::ReloadConfigs"));
				if (PerObjConfigObj)
				{
					// Intentionally using LoadConfig instead of ReloadConfig, since we do not want to call modify/preeditchange/posteditchange on the objects changed when GIsEditor
					PerObjConfigObj->LoadConfig(nullptr, nullptr, UE::LCPF_ReloadingConfigData | UE::LCPF_ReadParentSections, nullptr);
				}
			}
			else
			{
				UE_LOGF(LogGameFeatures, Warning, "Couldn't find PerObjectConfig class %ls for %ls while processing %ls, config changes won't be reloaded.", *ClassName, *ObjectName, *PluginConfig.Name.ToString());
			}
		}
		// Standard INI section case
		else
		{
			// Find the affected class and push updates to all instances of it, including children
			// @note:	Intentionally not using the propagation flags inherent in ReloadConfig to handle this, as it utilizes a naive complete object iterator
			//			and tanks performance pretty badly
			UClass* ObjClass = FindFirstObject<UClass>(*SectionName, EFindFirstObjectOptions::EnsureIfAmbiguous | EFindFirstObjectOptions::NativeFirst);
			if (ObjClass)
			{
				TArray<UObject*> FoundObjects;
				GetObjectsOfClass(ObjClass, FoundObjects, true, RF_NoFlags);
				for (UObject* CurFoundObj : FoundObjects)
				{
					if (IsValid(CurFoundObj))
					{
						// Intentionally using LoadConfig instead of ReloadConfig, since we do not want to call modify/preeditchange/posteditchange on the objects changed when GIsEditor
						CurFoundObj->LoadConfig(nullptr, nullptr, UE::LCPF_ReloadingConfigData | UE::LCPF_ReadParentSections, nullptr);
					}
				}
			}
		}
	}
}

#if WITH_EDITOR

TArray<UClass*> UGameFeatureData::GetDisallowedActions() const
{
	TArray<UClass*> DisallowedClasses;

	if (!GetDefault<UEditorExperimentalSettings>()->bEnableWorldPartitionExternalDataLayers)
	{
		DisallowedClasses.Add(UGameFeatureAction_AddWorldPartitionContent::StaticClass());
	}

	return DisallowedClasses;
}

void UGameFeatureData::GetDependencyDirectoriesFromAssetData(const FAssetData& AssetData, TArray<FString>& OutDependencyDirectories)
{
	const FString MountPoint = FPackageName::GetPackageMountPoint(AssetData.PackagePath.ToString()).ToString();

	TArray<FGuid> ContentBundleGuids = ContentBundlePaths::ParseContentBundleGuids(AssetData);
	for (const FGuid& ContentBundleGuid : ContentBundleGuids)
	{
		FString ContentBundleExternalActorPath;
		if (ContentBundlePaths::BuildContentBundleExternalActorPath(MountPoint, ContentBundleGuid, ContentBundleExternalActorPath))
		{
			const FString ExternalActorPath = ULevel::GetExternalActorsPath(ContentBundleExternalActorPath);
			OutDependencyDirectories.Add(ExternalActorPath);
		}
	}

	TArray<FExternalDataLayerUID> ExternalDataLayerUIDs;
	FExternalDataLayerHelper::GetExternalDataLayerUIDs(AssetData, ExternalDataLayerUIDs);
	for (const FExternalDataLayerUID& ExternalDataLayerUID : ExternalDataLayerUIDs)
	{
		FString ExternalDataLayerRootPath;
		if (FExternalDataLayerHelper::BuildExternalDataLayerRootPath(MountPoint, ExternalDataLayerUID, ExternalDataLayerRootPath))
		{
			const FString ExternalActorsPath = ULevel::GetExternalActorsPath(ExternalDataLayerRootPath);
			OutDependencyDirectories.Add(ExternalActorsPath);
		}
	}
}

void UGameFeatureData::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	TArray<FGuid> ContentBundleGuids;
	TArray<FExternalDataLayerUID> ExternalDataLayerUIDs;

	ForEachObjectWithOuter(this, [&ExternalDataLayerUIDs, &ContentBundleGuids](UObject* Object)
	{
		if (UGameFeatureAction_AddWPContent* WPAction = Cast<UGameFeatureAction_AddWPContent>(Object))
		{
			if (const UContentBundleDescriptor* ContentBundleDescriptor = WPAction->GetContentBundleDescriptor())
			{
				ContentBundleGuids.Add(ContentBundleDescriptor->GetGuid());
			}
		}

		if (UGameFeatureAction_AddWorldPartitionContent* WPAction = Cast<UGameFeatureAction_AddWorldPartitionContent>(Object))
		{
			if (const UExternalDataLayerAsset* ExternalDataLayerAsset = WPAction->GetExternalDataLayerAsset())
			{
				ExternalDataLayerUIDs.Add(ExternalDataLayerAsset->GetUID());
			}
		}
	});

	ContentBundlePaths::AddRegistryTags(Context, ContentBundleGuids);
	FExternalDataLayerHelper::AddAssetRegistryTags(Context, ExternalDataLayerUIDs);
}
#endif

FString UGameFeatureData::GetInstallBundleName(FStringView PluginName, bool bEvenIfDoesntExist /*= false*/)
{
	const FString BundleName = FString::Printf(TEXT("GFP_%.*s"), PluginName.Len(), PluginName.GetData());
	if (bEvenIfDoesntExist)
	{
		return BundleName;
	}

	if (InstallBundleUtil::HasInstallBundleInConfig(BundleName))
	{
		return BundleName;
	}
	else
	{
		return TEXT("");
	}
}

FString UGameFeatureData::GetOptionalInstallBundleName(FStringView PluginName, bool bEvenIfDoesntExist /*= false*/)
{
	const FString OptionalBundleName = FString::Printf(TEXT("GFP_%.*sOptional"), PluginName.Len(), PluginName.GetData());
	if (bEvenIfDoesntExist)
	{
		return OptionalBundleName;
	}

	if (InstallBundleUtil::HasInstallBundleInConfig(OptionalBundleName))
	{
		return OptionalBundleName;
	}
	else
	{
		return TEXT("");
	}
}

void UGameFeatureData::GetPluginName(FString& PluginName) const
{
	UGameFeatureData::GetPluginName(this, PluginName);
}

void UGameFeatureData::GetPluginName(const UGameFeatureData* GFD, FString& PluginName)
{
	if (GFD)
	{
		const bool bIsTransient = (GFD->GetFlags() & RF_Transient) != 0;
		if (bIsTransient)
		{
			PluginName = GFD->GetName();
		}
		else
		{
			const FString GameFeaturePath = GFD->GetOutermost()->GetName();
			if (ensureMsgf(UAssetManager::GetContentRootPathFromPackageName(GameFeaturePath, PluginName), TEXT("Must be a valid package path with a root. GameFeaturePath: %s"), *GameFeaturePath))
			{
				// Trim the leading and trailing slashes
				PluginName = PluginName.LeftChop(1).RightChop(1);
			}
			else
			{
				// Not a great fallback but better than nothing. Make sure this asset is in the right folder so we can get the plugin name.
				PluginName = GFD->GetName();
			}
		}
	}
}

bool UGameFeatureData::IsGameFeaturePluginRegistered(bool bCheckForRegistering /*= false*/) const
{
	FString PluginURL;
	FString PluginName;
	GetPluginName(PluginName);
	if (UGameFeaturesSubsystem::Get().GetPluginURLByName(PluginName, PluginURL))
	{
		return UGameFeaturesSubsystem::Get().IsGameFeaturePluginRegistered(PluginURL, bCheckForRegistering);
	}
	return false;
}

bool UGameFeatureData::IsGameFeaturePluginActive(bool bCheckForActivating /*= false*/) const
{
	FString PluginURL;
	FString PluginName;
	GetPluginName(PluginName);
	if (UGameFeaturesSubsystem::Get().GetPluginURLByName(PluginName, PluginURL))
	{
		return UGameFeaturesSubsystem::Get().IsGameFeaturePluginActive(PluginURL, bCheckForActivating);
	}
	return false;
}

#if WITH_EDITOR
FGameFeatureDataExternalAssetsPathCache::FGameFeatureDataExternalAssetsPathCache()
{
	// Install delegate on PathsAdded event
	// This is the only thing we watch to invalidate the cache
	// 
	// Reasoning:
	// 
	// Any newly added Actor in a previously absent EDL or CB for a level causes a directory to be created so we get invalidated and the path map is updated
	// Removed actors leave empty paths behind temporarily , we'll report a few empty paths, but no wrong dependency will be created from those empty paths
	// Newly mounted/unmounted plugins also fire this event so that'll update the cache 
	FExternalObjectAndActorDependencyGatherer::SetExternalAssetPathsProvider(this);

	// Of note....
	// 
	// If mounting 2 plugins in sequence, and one of those plugins has dependencies on the other
	// plugin there's a possibility we'll be gathering and updating the cache before the 2nd plugin is 
	// mounted. 
	// 
	// For example if plugin A has a world with EDL content in plugin B, if the dependencies for world A
	// are gathered before the plugin B is mounted we'll not detect it's actors and the gather 
	// will not be redone on world A after plugin B is mounted. 
}

FGameFeatureDataExternalAssetsPathCache::~FGameFeatureDataExternalAssetsPathCache()
{
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->OnPathsAdded().Remove(OnPathAddedDelegateHandle);
	}

	FExternalObjectAndActorDependencyGatherer::SetExternalAssetPathsProvider(nullptr);
}

void FGameFeatureDataExternalAssetsPathCache::OnPathsAdded(TConstArrayView<FStringView>)
{
	// next update will rebuild it
	bCacheIsUpToDate = false;
}

void FGameFeatureDataExternalAssetsPathCache::UpdateCache(const FUpdateCacheContext& Context)
{	
	if (bCacheIsUpToDate)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FGameFeatureDataExternalAssetsPathCache::UpdateCache);

	if (!OnPathAddedDelegateHandle.IsValid())
	{
		OnPathAddedDelegateHandle = IAssetRegistry::Get()->OnPathsAdded().AddRaw(this, &FGameFeatureDataExternalAssetsPathCache::OnPathsAdded);
	}

	bCacheIsUpToDate= true;
	PerLevelAssetDirectories.Reset();

	auto EnumerateAllAssetsOfTypeRecursive = [&Context](UClass* Class, bool bNativeOnly, auto AssetLambda)
	{
		if(bNativeOnly)
		{
			TArray<UClass*> DerivedClasses;
			GetDerivedClasses(Class, DerivedClasses, true);
			DerivedClasses.Add(Class);

			for(UClass* DerivedClass : DerivedClasses)
			{
				Context.AssetRegistryState.EnumerateAssetsByClassPathName(DerivedClass->GetClassPathName(), [&AssetLambda](const FAssetData* AssetData)->bool
				{
					return AssetLambda(*AssetData);
				});
			}
		}
		else
		{
			FARFilter Filter;	
			Filter.bRecursiveClasses = true;
			Filter.ClassPaths = { Class->GetClassPathName() };
				
			Context.AssetRegistryState.EnumerateAssets(Context.CompileFilterFunc(Filter), {}, AssetLambda);
		}
	};

	// Build set of all levels for validation while discovering them in external actors
	EnumerateAllAssetsOfTypeRecursive(UWorld::StaticClass(), true, [this](const FAssetData& AssetData)->bool
	{
		AllLevels.Add(AssetData.PackageName);
		return true;
	});

	EnumerateAllAssetsOfTypeRecursive(UGameFeatureData::StaticClass(), true, [this, &Context](const FAssetData& AssetData)->bool
	{
		auto GetLevelSubPaths = [this, &Context](FStringView RootPath, FStringView ParentPath, FName ParentPathName, auto GetLevelSubPathsFn)->void
		{
			Context.CachedPathTree.EnumerateSubPaths(ParentPathName, [&RootPath, &ParentPath, &GetLevelSubPathsFn,this, &ParentPathName](FName SubPath)
			{
				// Identify folder pattern where we switch from __ExternalActors__/EDL/EDLUID/The/Map/Path/MapName to the sub folders for External Actors
				// And verify against the Level set we found a real level path (just in case somebody likes really short paths)
				TStringBuilder<256> SubPathStringBuilder;
				SubPathStringBuilder << SubPath;

				FStringView LeafName = FPathViews::GetCleanFilename(FStringView(SubPathStringBuilder));
				if (LeafName.Len() == 1)
				{
					FStringView LevelString = ParentPath.RightChop(RootPath.Len());
					FName LevelPathName (LevelString);

					// could be a level
					if (AllLevels.Contains(LevelPathName))
					{
						// keep level 
						PerLevelAssetDirectories.Add(LevelPathName, ParentPathName);

						// once we've found one, there no point continuing
						return false;
					}
				}
				
				GetLevelSubPathsFn(RootPath, SubPathStringBuilder, SubPath, GetLevelSubPathsFn);

				return true;
			}, false);
		};

		TArray<FExternalDataLayerUID> EDLUIDs;
		FExternalDataLayerHelper::GetExternalDataLayerUIDs(AssetData, EDLUIDs);
		TArray<FGuid> ContentBundleGuids = ContentBundlePaths::ParseContentBundleGuids(AssetData);

		if (EDLUIDs.Num() || ContentBundleGuids.Num())
		{
			FString& MountPoint = GameFeatureDataAssetsToMountPoint.FindOrAdd(AssetData.PackagePath);
			if (MountPoint.IsEmpty())
			{
				MountPoint = FPackageName::GetPackageMountPoint(AssetData.PackagePath.ToString()).ToString();
			}

			for (const FExternalDataLayerUID& EDLUID : EDLUIDs)
			{
				FString EDLRootPath;
				if(FExternalDataLayerHelper::BuildExternalDataLayerActorsRootPath(MountPoint, EDLUID, EDLRootPath))
				{
					FName EDLRootPathName(EDLRootPath);
					GetLevelSubPaths(EDLRootPath, EDLRootPath, EDLRootPathName, GetLevelSubPaths);
				}
			}

		
			for (const FGuid& ContentBundleGuid : ContentBundleGuids)
			{
				FString CBRootPath;
				if (ContentBundlePaths::BuildContentBundleActorsRootPath(MountPoint, ContentBundleGuid, CBRootPath))
				{
					FName CBRootPathName(CBRootPath);
					GetLevelSubPaths(CBRootPath, CBRootPath, CBRootPathName, GetLevelSubPaths);
				}
			}
		}
		return true;
	});
}

TArray<FName> FGameFeatureDataExternalAssetsPathCache::GetPathsForPackage(FName LevelPath)
{
	TArray<FName> Paths;
	PerLevelAssetDirectories.MultiFind(LevelPath, Paths);
	return Paths;
}

#endif //#if WITH_EDITOR

#undef LOCTEXT_NAMESPACE

