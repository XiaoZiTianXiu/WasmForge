// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "Settings/ExportUserSettings.h"

#include "ProvenanceEditorWorkflowUserSettings.generated.h"

/** The user's own preferences for how editor workflows record provenance. */
UCLASS(config = EditorPerProjectUserSettings, meta = (DisplayName = "Provenance Editor Workflows"))
class ASSETPROVENANCEEDITORWORKFLOWS_API UProvenanceEditorWorkflowUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, config, Category = "General", meta = (ShowOnlyInnerProperties))
	FAssetProvenanceEditorWorkflows_ExportUserSettings Export;
};
