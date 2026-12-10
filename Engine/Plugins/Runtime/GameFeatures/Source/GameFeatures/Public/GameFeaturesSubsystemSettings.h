// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "GameFeaturesSubsystemSettings.generated.h"

#define UE_API GAMEFEATURES_API

/** Settings for the Game Features framework */
UCLASS(MinimalAPI, config=Game, defaultconfig, meta = (DisplayName = "Game Features"))
class UGameFeaturesSubsystemSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UE_API UGameFeaturesSubsystemSettings();

	/** State/Bundle to always load on clients */
	static UE_API const FName LoadStateClient;

	/** State/Bundle to always load on dedicated server */
	static UE_API const FName LoadStateServer;

	/** Name of a singleton class to spawn as the game feature project policy. If empty, it will spawn the default one (UDefaultGameFeaturesProjectPolicies) */
	UPROPERTY(config, EditAnywhere, Category=DefaultClasses, meta=(MetaClass="/Script/GameFeatures.GameFeaturesProjectPolicies", DisplayName="Game Feature Project Policy Class", ConfigRestartRequired=true))
	FSoftClassPath GameFeaturesManagerClassName;

	/** List of plugins that are forcibly enabled (e.g., via a hotfix) */
	UPROPERTY(config, EditAnywhere, Category = GameFeatures)
	TArray<FString> EnabledPlugins;

	/** List of plugins that are forcibly disabled (e.g., via a hotfix) */
	UPROPERTY(config, EditAnywhere, Category=GameFeatures)
	TArray<FString> DisabledPlugins;

	/** List of metadata (additional keys) to try parsing from the .uplugin to provide to FGameFeaturePluginDetails */
	UPROPERTY(config, EditAnywhere, Category=GameFeatures)
	TArray<FString> AdditionalPluginMetadataKeys;

	/** 
	  * Returns true if the specified (normalized or full) path is a game feature plugin
	  * Safe to call from any thread.
	  */ 
	UE_API bool IsValidGameFeaturePlugin(const FString& PluginDescriptorFilename) const;
	UE_API bool IsValidGameFeaturePlugin(FStringView PluginDescriptorFilename) const;

	/**
	 * Returns true if any currently enabled plugin is a built-in game feature plugin (see IsValidGameFeaturePlugin).
	 * A project without one has nothing that needs game feature data to be loadable.
	 */
	UE_API bool HasEnabledBuiltInGameFeaturePlugin() const;

};

#undef UE_API
