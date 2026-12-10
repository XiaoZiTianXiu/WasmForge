// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"

#include "PSDImporterEditorSettings.generated.h"

/**
 * DM Texture Set Settings
 */
UCLASS(Config = EditorPerProjectUserSettings, meta = (DisplayName = "PSD Importer"))
class UPSDImporterEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPSDImporterEditorSettings();
	virtual ~UPSDImporterEditorSettings() override = default;

	static UPSDImporterEditorSettings* Get();

	UPROPERTY(Config, EditAnywhere, Category = "PSD Importer|Importer Defaults")
	bool bResizeLayersToDocument;

	UPROPERTY(Config, EditAnywhere, Category = "PSD Importer|Importer Defaults")
	bool bImportInvisibleLayers;
};
