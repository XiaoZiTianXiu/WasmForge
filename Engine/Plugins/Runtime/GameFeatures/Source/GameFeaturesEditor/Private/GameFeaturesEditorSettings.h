// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "Engine/DeveloperSettings.h"
#include "Templates/SubclassOf.h"
#include "GameFeaturesEditorSettings.generated.h"

class UGameFeatureData;

/*
* Data for specifying a usable plugin template. 
*	-Plugin templates are a folder/file structure that are duplicated and renamed
*	 by the plugin creation wizard to easily create new plugins with a standard
*	 format.
* See PluginUtils.h for more information.
*/
USTRUCT()
struct FPluginTemplateData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = PluginTemplate, meta = (RelativePath))
	FDirectoryPath Path;

	UPROPERTY(EditAnywhere, Category = PluginTemplate)
	FText Label;

	UPROPERTY(EditAnywhere, Category = PluginTemplate)
	FText Description;

	/** Optional sub folder that new plugins will be created in. */
	UPROPERTY(EditAnywhere, Category = PluginTemplate)
	FString DefaultSubfolder;

	/** Optional plugin name to default the new plugin to. */
	UPROPERTY(EditAnywhere, Category = PluginTemplate)
	FString DefaultPluginName;

	/** The default class of game feature data to create for new game feature plugins (if not set, UGameFeatureData will be used) */
	UPROPERTY(config, EditAnywhere, Category = Plugins)
	TSubclassOf<UGameFeatureData> DefaultGameFeatureDataClass;

	/** The default name of the created game feature data assets. If empty, will use the plugin name. */
	UPROPERTY(config, EditAnywhere, Category = Plugins)
	FString DefaultGameFeatureDataName;

	/** If true, the created plugin will be enabled by default without needing to be added to the project file. */
	UPROPERTY(config, EditAnywhere, Category = Plugins)
	bool bIsEnabledByDefault = false;
	
	/** Optional path to a post create python script that will run when new plugins are created from this template. */
	UPROPERTY(config, EditAnywhere, Category = Plugins, meta = (RelativePath))
	FFilePath PostCreatePythonScriptPath;
	
	/** Optional post create python script arguments. */
	UPROPERTY(config, EditAnywhere, Category = Plugins)
	FString PostCreatePythonScriptArguments;

	/** Names of existing plugins that should gain a reference to the newly created plugin.
	 *  Each listed plugin's .uplugin is rewritten (via IPlugin::UpdateDescriptor) to add a
	 *  reference (bEnabled / bOptional controlled by the two flags below) to the new plugin.
	 *  The .uplugin is checked out via source control first when SCC is enabled. */
	UPROPERTY(config, EditAnywhere, Category = PluginTemplate)
	TArray<FString> DefaultParentPlugins;

	/** When DefaultParentPlugins adds a reference, bEnabled value to write on the reference.
	 *  Defaults to true (the common case). */
	UPROPERTY(config, EditAnywhere, Category = PluginTemplate)
	bool bDefaultParentReferenceEnabled = true;

	/** When DefaultParentPlugins adds a reference, bOptional value to write on the reference.
	 *  Defaults to false. Set to true for "root-style" parent plugins that are intentionally a
	 *  loose container of members — matches the pattern used by the existing Root GFP setup. */
	UPROPERTY(config, EditAnywhere, Category = PluginTemplate)
	bool bDefaultParentReferenceOptional = false;

};


UCLASS(MinimalAPI, config = Editor, defaultconfig)
class UGameFeaturesEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	// Array of Plugin templates. Allows projects to specify reusable plugin templates for the plugin creation wizard.
	UPROPERTY(config, EditAnywhere, Category = Plugins)
	TArray<FPluginTemplateData> PluginTemplates;

	/** When a plugin is added via DefaultParentPlugins, also alpha-sort the parent's Plugins[]
	 *  array by name. Off by default to preserve hand-authored ordering of plugin references. */
	UPROPERTY(config, EditAnywhere, Category = Plugins)
	bool bSortParentPluginReferencesOnAdd = false;
};
