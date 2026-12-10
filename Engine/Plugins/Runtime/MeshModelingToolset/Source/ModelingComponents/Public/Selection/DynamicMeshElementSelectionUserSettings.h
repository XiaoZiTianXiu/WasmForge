// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "Math/Color.h"
#include "Selection/DynamicMeshElementSelectionMechanic.h"
#include "Selection/GeometrySelectionVisualizer.h"

#include "DynamicMeshElementSelectionUserSettings.generated.h"

#define UE_API MODELINGCOMPONENTS_API

/** Mesh element selection settings shared by every selection mechanic and mode, saved per user. */
UCLASS(MinimalAPI, config = EditorPerProjectUserSettings)
class UDynamicMeshElementSelectionUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	//~ UDeveloperSettings
	virtual FName GetCategoryName() const override { return FName("Plugins"); }
	virtual FName GetSectionName() const override { return FName("MeshElementSelection"); }
#if WITH_EDITOR
	UE_API virtual FText GetSectionText() const override;
	UE_API virtual FText GetSectionDescription() const override;
#endif

	//~ UObject
	UE_API virtual void PostInitProperties() override;
#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& InPropertyChangedEvent) override;
#endif

	UE_API UE::Geometry::FGeometrySelectionVisualizerStyle GetVisualizerStyle() const;
	UE_API void SetVisualizerStyle(const UE::Geometry::FGeometrySelectionVisualizerStyle& InStyle);

	float GetPointSize() const { return PointSize; }
	UE_API void SetPointSize(float InPointSize);

	float GetLineWidth() const { return LineWidth; }
	UE_API void SetLineWidth(float InLineWidth);

	float GetOccludedBrightness() const { return OccludedBrightness; }
	UE_API void SetOccludedBrightness(float InOccludedBrightness);

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.")
	UE_API FDynamicMeshElementSelectionSettings GetSelectionSettings() const;

	UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.")
	UE_API void SetSelectionSettings(const FDynamicMeshElementSelectionSettings& InSettings);
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

	/** Broadcast when the point size, line width, occluded brightness or colors change, including edits in Editor Preferences. */
	FSimpleMulticastDelegate OnDisplaySettingsChanged;

	/** Broadcast when the selection mode, drag tool, back face or occlusion setting changes. */
	FSimpleMulticastDelegate OnSelectionSettingsChanged;

private:
	void ApplyDisplaySettings();

	/** Point diameter in pixels before DPI scaling. Zero hides points. */
	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (ClampMin = "0.0", UIMax = "20.0"))
	float PointSize = 8.0f;

	/** Line width in pixels before DPI scaling. Zero hides lines. */
	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (ClampMin = "0.0", UIMax = "10.0"))
	float LineWidth = 1.5f;

	/** Brightness of elements behind the mesh, which are only drawn in wireframe view modes. One draws them like visible elements. */
	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OccludedBrightness = 0.5f;

	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (HideAlphaChannel))
	FLinearColor UnselectedColor = FLinearColor(.068478f, 0.56478f, 0.708376f, .5f);

	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (HideAlphaChannel))
	FLinearColor SelectedColor = FLinearColor(0.982251f, 0.672443f, 0.029557f, .5f);

	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (HideAlphaChannel))
	FLinearColor HoverOverSelectedColor = FLinearColor(1.0f, 0.943014f, 0.74f);

	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (HideAlphaChannel))
	FLinearColor HoverOverUnselectedColor = FLinearColor(1.0f, 0.25f, 0.712328f, .5f);

	UPROPERTY(config, EditAnywhere, Category = "Display", meta = (HideAlphaChannel))
	FLinearColor SoftSelectedColor = FLinearColor::Red;

	UPROPERTY(config)
	int32 TopologyType = 1;

	UPROPERTY(config)
	int32 ElementType = 1;

	UPROPERTY(config)
	int32 DragTool = 1;

	UPROPERTY(config)
	bool bHitBackFaces = true;

	UPROPERTY(config)
	bool bIncludeOccluded = false;
};

#undef UE_API
