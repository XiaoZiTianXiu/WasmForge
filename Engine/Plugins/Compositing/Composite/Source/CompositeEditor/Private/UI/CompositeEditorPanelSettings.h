// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositeEditorSettingsTypes.h"
#include "UObject/Object.h"
#include "CompositeEditorPanelSettings.generated.h"

class UMaterialInterface;

/** Settings for the Composure panel */
UCLASS(MinimalAPI, Config=EditorPerProjectUserSettings)
class UCompositeEditorPanelSettings : public UObject
{
	GENERATED_BODY()

public:
	/** Whether the selected material is applied to actors that are added to the composite meshes list in the Plate layer */
	UPROPERTY(Config)
	bool bAutoApplyCompositeMeshMaterial = true;

	/** The material type to apply to actors that are added to the composite meshes list in the Plate layer */
	UPROPERTY(Config)
	ECompositeMeshAppliedMaterialType CompositeMeshMaterialType = ECompositeMeshAppliedMaterialType::LitMaskedMaterial;

	/** Custom material to apply when CompositeMeshMaterialType is CustomMaterial. */
	UPROPERTY(Config)
	TSoftObjectPtr<UMaterialInterface> CustomCompositeMeshMaterial;

	/** List of columns that have been hidden by the user in the composite meshes list in the Plate layer */
	UPROPERTY(Config)
	TArray<FName> CompositeMeshTableHiddenColumns = TArray<FName>();

	/** Indicates that actor pickers in the Composure panel will sync their selection with the editor selection */
	UPROPERTY(Config)
	bool bSyncActorSelection = true;

	/** Composite mesh visualization mode driving the MPC_Composite.MeshVisualization scalar. */
	UPROPERTY(Config)
	ECompositeMeshVisualizationMode MeshVisualizationMode = ECompositeMeshVisualizationMode::Disabled;

	/** Whether passes added or dropped onto a plate layer row in the Composure panel go to its media passes rather than its layer passes */
	UPROPERTY(Config)
	bool bAddPlatePassesToMediaPasses = true;
};
