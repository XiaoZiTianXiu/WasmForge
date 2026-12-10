// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PSDImporterEditorSettings.h"

UPSDImporterEditorSettings::UPSDImporterEditorSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("PSD Importer");

	bResizeLayersToDocument = false;
	bImportInvisibleLayers = false;
}

UPSDImporterEditorSettings* UPSDImporterEditorSettings::Get()
{
	return GetMutableDefault<UPSDImporterEditorSettings>();
}
