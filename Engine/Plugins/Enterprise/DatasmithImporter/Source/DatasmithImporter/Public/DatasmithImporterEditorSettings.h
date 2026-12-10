// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DatasmithImporterEditorSettings.generated.h"

UCLASS(config=EditorSettings, MinimalAPI)
class UDatasmithImporterEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	UDatasmithImporterEditorSettings();

	UPROPERTY(config)
	bool bOfflineImporter;

};
