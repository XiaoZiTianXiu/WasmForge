// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"

#include "AgentPluginToolsetSettings.generated.h"

UCLASS(Config = EditorPerProjectUserSettings, meta = (DisplayName = "Agent Plugin Toolset"), MinimalAPI)
class UAgentPluginToolsetSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Config, Category = "Agent Plugins", meta = (ToolTip = "Plugin directories and manifest-free personal directories that contain skills or agents."))
	TArray<FDirectoryPath> AgentPluginDirectories;

	virtual FName GetContainerName() const override { return TEXT("Editor"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("Agent Plugin Toolset"); }
	virtual bool SupportsAutoRegistration() const override { return false; }
	virtual void OverrideConfigSection(FString& InOutSectionName) override { InOutSectionName = TEXT("/Script/AgentPluginToolset.AgentPluginToolsetSettings"); }

	AGENTPLUGINTOOLSETEDITOR_API TArray<FString> GetAgentPluginDirectoryPaths() const;
	AGENTPLUGINTOOLSETEDITOR_API void SetAgentPluginDirectoryPaths(const TArray<FString>& AgentPluginDirectoryPaths);
	AGENTPLUGINTOOLSETEDITOR_API void ApplySettings() const;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
};
