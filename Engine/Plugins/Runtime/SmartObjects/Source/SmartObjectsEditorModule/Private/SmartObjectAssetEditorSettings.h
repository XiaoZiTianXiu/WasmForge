// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SmartObjectAssetEditorSettings.generated.h"

/**
 * Settings for the SmartObject asset editor
 */
UCLASS(config=EditorPerProjectUserSettings)
class USmartObjectAssetEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	USmartObjectAssetEditorSettings();

	/** Indicates whether or not the grid must be shown by default when the editor is opened */
	UPROPERTY(config, EditAnywhere, Category="Grid")
	bool bShowGridByDefault;
};
