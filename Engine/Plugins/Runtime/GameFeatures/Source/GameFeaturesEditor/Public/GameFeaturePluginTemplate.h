// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IPluginsEditorFeature.h"
#include "GameFeatureData.h"
#include "PluginDescriptor.h"

#define UE_API GAMEFEATURESEDITOR_API

/**
 * Used to create custom templates for GameFeaturePlugins.
 */
struct FGameFeaturePluginTemplateDescription : public FPluginTemplateDescription
{
	UE_API FGameFeaturePluginTemplateDescription(FText InName, FText InDescription, FString InOnDiskPath, FString InDefaultSubfolder, FString InDefaultPluginName
		, TSubclassOf<UGameFeatureData> GameFeatureDataClassOverride, FString GameFeatureDataNameOverride, EPluginEnabledByDefault InEnabledByDefault
		, FString InPostCreatePythonScriptPath, FString InPostCreatePythonScriptArguments
		, TArray<FString> InDefaultParentPlugins = TArray<FString>(), bool bInDefaultParentReferenceEnabled = true, bool bInDefaultParentReferenceOptional = false);

	UE_API virtual bool ValidatePathForPlugin(const FString& ProposedAbsolutePluginPath, FText& OutErrorMessage) override;
	UE_API virtual void UpdatePathWhenTemplateSelected(FString& InOutPath) override;
	UE_API virtual void UpdatePathWhenTemplateUnselected(FString& InOutPath) override;

	UE_API virtual void UpdatePluginNameTextWhenTemplateSelected(FText& OutPluginNameText) override;
	UE_API virtual void UpdatePluginNameTextWhenTemplateUnselected(FText& OutPluginNameText) override;

	UE_API virtual void CustomizeDescriptorBeforeCreation(FPluginDescriptor& Descriptor) override;
	UE_API virtual void OnPluginCreated(TSharedPtr<IPlugin> NewPlugin, FText& OutError) override;

	UE_API FString GetGameFeatureRoot() const;
	UE_API bool IsRootedInGameFeaturesRoot(const FString& InStr) const;

	FString DefaultSubfolder;
	FString DefaultPluginName;
	TSubclassOf<UGameFeatureData> GameFeatureDataClass;
	FString GameFeatureDataName;
	EPluginEnabledByDefault PluginEnabledByDefault = EPluginEnabledByDefault::Disabled;
	TArray<FString> DefaultParentPlugins;
	bool bDefaultParentReferenceEnabled = true;
	bool bDefaultParentReferenceOptional = false;
};

#undef UE_API
