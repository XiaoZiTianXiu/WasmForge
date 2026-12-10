// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFeaturePluginTemplate.h"

#include "Algo/Sort.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "GameFeaturesEditorSettings.h"
#include "GameFeaturesSubsystem.h"
#include "GameFeaturesSubsystemSettings.h"
#include "HAL/FileManager.h"
#include "ISourceControlModule.h"
#include "ISourceControlOperation.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Text.h"
#include "Misc/Paths.h"
#include "PluginDescriptor.h"
#include "PluginReferenceDescriptor.h"
#include "SourceControlOperations.h"
#include "Subsystems/AssetEditorSubsystem.h"

#define LOCTEXT_NAMESPACE "GameFeatures"

FGameFeaturePluginTemplateDescription::FGameFeaturePluginTemplateDescription(FText InName, FText InDescription, FString InOnDiskPath, FString InDefaultSubfolder, FString InDefaultPluginName, TSubclassOf<UGameFeatureData> GameFeatureDataClassOverride, FString GameFeatureDataNameOverride, EPluginEnabledByDefault InEnabledByDefault, FString InPostCreatePythonScriptPath, FString InPostCreatePythonScriptArguments, TArray<FString> InDefaultParentPlugins, bool bInDefaultParentReferenceEnabled, bool bInDefaultParentReferenceOptional)
	: FPluginTemplateDescription(InName, InDescription, InOnDiskPath, /*bCanContainContent=*/ true, EHostType::Runtime, ELoadingPhase::Default, /*InSupportsContentOnlyProjects=*/ true, InPostCreatePythonScriptPath, InPostCreatePythonScriptArguments)
{
	SortPriority = 10;
	bCanBePlacedInEngine = false;
	DefaultSubfolder = InDefaultSubfolder;
	DefaultPluginName = InDefaultPluginName;
	GameFeatureDataName = !GameFeatureDataNameOverride.IsEmpty() ? GameFeatureDataNameOverride : FString();
	GameFeatureDataClass = GameFeatureDataClassOverride != nullptr ? GameFeatureDataClassOverride : TSubclassOf<UGameFeatureData>(UGameFeatureData::StaticClass());
	PluginEnabledByDefault = InEnabledByDefault;
	DefaultParentPlugins = MoveTemp(InDefaultParentPlugins);
	bDefaultParentReferenceEnabled = bInDefaultParentReferenceEnabled;
	bDefaultParentReferenceOptional = bInDefaultParentReferenceOptional;
}

namespace UE::GameFeatures::Private
{
	// Adds NewPlugin as a Plugins[] reference to each of ParentPluginNames. Idempotent: a parent
	// already referencing NewPlugin is skipped. Self-references and empty entries are skipped with
	// a warning log (template config is bad). Per-parent failures are accumulated into OutFailures.
	static void AddPluginToParentDescriptors(
		const TSharedRef<IPlugin>& NewPlugin,
		const TArray<FString>& ParentPluginNames,
		bool bReferenceEnabled,
		bool bReferenceOptional,
		bool bSortReferencesOnAdd,
		TArray<FText>& OutFailures)
	{
		const FString& NewPluginName = NewPlugin->GetName();

		ISourceControlModule& SCCModule = ISourceControlModule::Get();
		const bool bSourceControlEnabled = SCCModule.IsEnabled();

		for (const FString& ParentName : ParentPluginNames)
		{
			// Plugin names are case-insensitive throughout UE (IPluginManager::FindPlugin,
			// .uplugin filename matching), so this guard must match that semantics — otherwise
			// a different-cased entry would slip past and resolve back to the new plugin.
			if (ParentName.IsEmpty())
			{
				UE_LOG(LogGameFeatures, Warning,
					TEXT("DefaultParentPlugins for plugin '%s' contains an empty entry — skipping. Check the template config."),
					*NewPluginName);
				continue;
			}
			if (ParentName.Equals(NewPluginName, ESearchCase::IgnoreCase))
			{
				UE_LOG(LogGameFeatures, Warning,
					TEXT("DefaultParentPlugins for plugin '%s' contains a self-reference — skipping. Check the template config."),
					*NewPluginName);
				continue;
			}

			TSharedPtr<IPlugin> ParentPlugin = IPluginManager::Get().FindPlugin(ParentName);
			if (!ParentPlugin.IsValid())
			{
				OutFailures.Add(FText::Format(
					LOCTEXT("ParentPluginNotFound", "Parent plugin '{0}' was not found."),
					FText::FromString(ParentName)));
				continue;
			}

			FPluginDescriptor NewDescriptor = ParentPlugin->GetDescriptor();

			// Idempotency: skip if the parent already references the new plugin (case-insensitive
			// to match how plugin names are looked up elsewhere).
			const bool bAlreadyReferenced = NewDescriptor.Plugins.ContainsByPredicate(
				[&NewPluginName](const FPluginReferenceDescriptor& Reference)
				{
					return Reference.Name.Equals(NewPluginName, ESearchCase::IgnoreCase);
				});
			if (bAlreadyReferenced)
			{
				continue;
			}

			FPluginReferenceDescriptor NewReference(NewPluginName);
			NewReference.bEnabled = bReferenceEnabled;
			NewReference.bOptional = bReferenceOptional;
			NewDescriptor.Plugins.Add(MoveTemp(NewReference));

			if (bSortReferencesOnAdd)
			{
				Algo::Sort(NewDescriptor.Plugins,
					[](const FPluginReferenceDescriptor& A, const FPluginReferenceDescriptor& B)
					{
						return A.Name < B.Name;
					});
			}

			if (bSourceControlEnabled)
			{
				ISourceControlProvider& Provider = SCCModule.GetProvider();
				const FString& DescriptorFileName = ParentPlugin->GetDescriptorFileName();
				TSharedPtr<ISourceControlState, ESPMode::ThreadSafe> State =
					Provider.GetState(DescriptorFileName, EStateCacheUsage::ForceUpdate);
				if (State.IsValid() && State->CanCheckout())
				{
					Provider.Execute(ISourceControlOperation::Create<FCheckOut>(), DescriptorFileName);
				}
			}

			FText FailReason;
			if (!ParentPlugin->UpdateDescriptor(NewDescriptor, FailReason))
			{
				OutFailures.Add(FText::Format(
					LOCTEXT("ParentPluginUpdateFailed", "Failed to update parent plugin '{0}': {1}"),
					FText::FromString(ParentName),
					FailReason));
			}
		}
	}
}

bool FGameFeaturePluginTemplateDescription::ValidatePathForPlugin(const FString& ProposedAbsolutePluginPath, FText& OutErrorMessage)
{
	if (!IsRootedInGameFeaturesRoot(ProposedAbsolutePluginPath))
	{
		OutErrorMessage = LOCTEXT("InvalidPathForGameFeaturePlugin", "Game features must be inside the Plugins/GameFeatures folder");
		return false;
	}

	OutErrorMessage = FText::GetEmpty();
	return true;
}

void FGameFeaturePluginTemplateDescription::UpdatePathWhenTemplateSelected(FString& InOutPath)
{
	if (!IsRootedInGameFeaturesRoot(InOutPath))
	{
		InOutPath = GetGameFeatureRoot();
	}
}

void FGameFeaturePluginTemplateDescription::UpdatePathWhenTemplateUnselected(FString& InOutPath)
{
	InOutPath = IFileManager::Get().ConvertToAbsolutePathForExternalAppForWrite(*FPaths::ProjectPluginsDir());
	FPaths::MakePlatformFilename(InOutPath);
}

void FGameFeaturePluginTemplateDescription::UpdatePluginNameTextWhenTemplateSelected(FText& OutPluginNameText)
{
	OutPluginNameText = FText::FromString(DefaultPluginName);
}

void FGameFeaturePluginTemplateDescription::UpdatePluginNameTextWhenTemplateUnselected(FText& OutPluginNameText)
{
	OutPluginNameText = FText::GetEmpty();
}

void FGameFeaturePluginTemplateDescription::CustomizeDescriptorBeforeCreation(FPluginDescriptor& Descriptor)
{
	Descriptor.bExplicitlyLoaded = true;
	Descriptor.AdditionalFieldsToWrite.FindOrAdd(TEXT("BuiltInInitialFeatureState")) = MakeShared<FJsonValueString>(TEXT("Active"));
	Descriptor.Category = TEXT("Game Features");

	// Game features should not be enabled by default if the game wants to strictly manage default settings in the target settings
	Descriptor.EnabledByDefault = PluginEnabledByDefault;

	if (Descriptor.Modules.Num() > 0)
	{
		Descriptor.Modules[0].Name = FName(*(Descriptor.Modules[0].Name.ToString() + TEXT("Runtime")));
	}
}

void FGameFeaturePluginTemplateDescription::OnPluginCreated(TSharedPtr<IPlugin> NewPlugin, FText& OutError)
{
	// Add the new plugin as a reference on each configured parent plugin first, while the work
	// is still synchronous — so OutError reflects any parent-update failures. The subsequent
	// LoadBuiltInGameFeaturePlugin call kicks off async work and its result is not surfaced here.
	if (NewPlugin.IsValid() && !DefaultParentPlugins.IsEmpty())
	{
		const bool bSortOnAdd = GetDefault<UGameFeaturesEditorSettings>()->bSortParentPluginReferencesOnAdd;

		TArray<FText> Failures;
		UE::GameFeatures::Private::AddPluginToParentDescriptors(
			NewPlugin.ToSharedRef(),
			DefaultParentPlugins,
			bDefaultParentReferenceEnabled,
			bDefaultParentReferenceOptional,
			bSortOnAdd,
			Failures);

		if (!Failures.IsEmpty())
		{
			OutError = FText::Format(
				LOCTEXT("DefaultParentPluginsFailed", "Failed to add '{0}' to one or more parent plugins:\n{1}"),
				FText::FromString(NewPlugin->GetName()),
				FText::Join(FText::FromString(TEXT("\n")), Failures));
		}
	}

	// If the template includes an existing game feature data, do not create a new one.
	TArray<FAssetData> ObjectList;
	FARFilter AssetFilter;
	AssetFilter.ClassPaths.Add(UGameFeatureData::StaticClass()->GetClassPathName());
	AssetFilter.PackagePaths.Add(FName(NewPlugin->GetMountedAssetPath()));
	AssetFilter.bRecursiveClasses = true;
	AssetFilter.bRecursivePaths = true;

	IAssetRegistry::GetChecked().GetAssets(AssetFilter, ObjectList);

	UObject* GameFeatureDataAsset = nullptr;

	if (ObjectList.Num() <= 0)
	{
		// Create the game feature data asset
		FAssetToolsModule& AssetToolsModule = FModuleManager::Get().LoadModuleChecked<FAssetToolsModule>("AssetTools");
		FString const& AssetName = !GameFeatureDataName.IsEmpty() ? GameFeatureDataName : NewPlugin->GetName();
		GameFeatureDataAsset = AssetToolsModule.Get().CreateAsset(AssetName, NewPlugin->GetMountedAssetPath(), GameFeatureDataClass, /*Factory=*/ nullptr);
	}
	else
	{
		GameFeatureDataAsset = ObjectList[0].GetAsset();
	}


	// Activate the new game feature plugin
	auto AdditionalFilter = [](const FString&, const FGameFeaturePluginDetails&, FBuiltInGameFeaturePluginBehaviorOptions&) -> bool { return true; };
	UGameFeaturesSubsystem::Get().LoadBuiltInGameFeaturePlugin(NewPlugin.ToSharedRef(), AdditionalFilter,
		FGameFeaturePluginLoadComplete::CreateLambda([GameFeatureDataAsset](const UE::GameFeatures::FResult&)
			{
				// Edit the new game feature data
				if (GameFeatureDataAsset != nullptr)
				{
					GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(GameFeatureDataAsset);
				}
			}));
}

FString FGameFeaturePluginTemplateDescription::GetGameFeatureRoot() const
{
	FString Result = IFileManager::Get().ConvertToAbsolutePathForExternalAppForWrite(*(FPaths::ProjectPluginsDir() / TEXT("GameFeatures/")));

	// Append the optional subfolder if specified.
	if (!DefaultSubfolder.IsEmpty())
	{
		Result /= DefaultSubfolder + TEXT("/");
	}

	FPaths::MakePlatformFilename(Result);
	return Result;
}

bool FGameFeaturePluginTemplateDescription::IsRootedInGameFeaturesRoot(const FString& InStr) const
{
	const FString ConvertedPath = FPaths::ConvertRelativePathToFull(FPaths::CreateStandardFilename(InStr / TEXT("test.uplugin")));
	return GetDefault<UGameFeaturesSubsystemSettings>()->IsValidGameFeaturePlugin(ConvertedPath);
}

#undef LOCTEXT_NAMESPACE