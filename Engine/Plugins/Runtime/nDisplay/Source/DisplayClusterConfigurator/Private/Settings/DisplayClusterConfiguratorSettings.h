// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterConfiguratorSettings.generated.h"


/**
 * nDisplay Config Editor preferences (Editor Preferences > Plugins > nDisplay Editor), per user and project.
 * Script edits (edit_property, set_editor_property) are saved to EditorPerProjectUserSettings.ini and applied to open
 * Config Editor viewports immediately.
 */
UCLASS(config = EditorPerProjectUserSettings, BlueprintType)
class UDisplayClusterConfiguratorEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	UDisplayClusterConfiguratorEditorSettings();

#if WITH_EDITOR
	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

	/** Broadcast after the settings changed and were saved. The name is the changed property; NAME_None when unknown. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSettingsChanged, FName /*PropertyName*/);
	static FOnSettingsChanged& OnSettingsChanged();

	/** Camera view location when resetting the camera. */
	UPROPERTY(config, EditAnywhere, Category = "Viewport")
	FVector EditorDefaultCameraLocation;

	/** Camera view rotation when resetting the camera. */
	UPROPERTY(config, EditAnywhere, Category = "Viewport")
	FRotator EditorDefaultCameraRotation;
	
	/** Shows the floor in the 3d editor viewport. */
	UPROPERTY(config, EditAnywhere, Category = "3D Preview")
	bool bEditorShowFloor;

	/** Shows the grid in the 3d editor viewport. */
	UPROPERTY(config, EditAnywhere, Category = "3D Preview")
	bool bEditorShowGrid;
	
	/** Displays the world origin at 0, 0, 0 */
	UPROPERTY(config, EditAnywhere, Category = "3D Preview")
	bool bEditorShowWorldOrigin;

	/** Shows the preview in editor */
	UPROPERTY(config, EditAnywhere, Category = "3D Preview")
	bool bEditorShowPreview;

	/** Shows names of the viewport in 3d space. */
	UPROPERTY(config, EditAnywhere, Category = "3D Preview")
	bool bEditorShow3DViewportNames;

	/** Export a config automatically on save. Requires a config initially exported. */
	UPROPERTY(config, EditAnywhere, Category = "Config File")
	bool bExportOnSave;

	/**
	 * Automatically update assets saved by older versions to the most current version. It is strongly recommended to leave this on.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Version Updates")
	bool bUpdateAssetsOnStartup;

	/**
	 * Display a progress bar when updating assets to a new version.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Version Updates", meta = (EditCondition = "bUpdateAssetsOnStartup"))
	bool bDisplayAssetUpdateProgress;

	/** The visual scale of the Xform static mesh */
	UPROPERTY(config, EditAnywhere, Category = "Xforms", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float VisXformScale;

	/** Whether to show the Xform static mesh */
	UPROPERTY(config, EditAnywhere, Category = "Xforms")
	bool bShowVisXforms;

	/** Anti aliasing in 3d viewport. */
	UPROPERTY(config, EditAnywhere, Category = "3D Preview")
	bool bEditorEnableAA;

	/** The last position on the new asset dialog box. */
	UPROPERTY(config)
	int32 NewAssetIndex;
};
