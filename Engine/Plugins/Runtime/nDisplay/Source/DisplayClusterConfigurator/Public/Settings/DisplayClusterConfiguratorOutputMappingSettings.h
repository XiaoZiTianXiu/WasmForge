// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "DisplayClusterConfiguratorOutputMappingSettings.generated.h"

#define UE_API DISPLAYCLUSTERCONFIGURATOR_API

/** How the Output Mapping view's "Auto-Arrange Hosts" lays out the cluster nodes of a host. */
UENUM(BlueprintType)
enum class EDisplayClusterHostArrangementType : uint8
{
	Horizontal,
	Vertical,
	/** Horizontal rows that wrap at WrapThreshold. */
	Wrap,
	/** Rows of GridSize nodes. */
	Grid
};

/** Display and editing options of the Output Mapping canvas (its toolbar's view options). */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATOR_API FDisplayClusterOutputMappingCanvasSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bShowRuler = true;

	/** Show each window's name, resolution and position. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bShowWindowInfo = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bShowWindowCornerImage = true;

	/** Show viewports that lie outside their window. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bShowOutsideViewports = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bAllowClusterItemOverlap = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bKeepClusterNodesInHosts = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bLockViewports = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bLockClusterNodes = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas")
	bool bTintSelectedViewports = true;

	/** Canvas zoom; 1 = 100%. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Canvas", meta = (ClampMin = "0.01", UIMin = "0.01"))
	float ViewScale = 1.0f;
};

/** How the Output Mapping view arranges cluster nodes inside hosts. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATOR_API FDisplayClusterHostArrangementSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Host Arrangement")
	EDisplayClusterHostArrangementType ArrangementType = EDisplayClusterHostArrangementType::Wrap;

	/** Wrap: maximum row width, in pixels. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Host Arrangement")
	float WrapThreshold = 5400.0f;

	/** Grid: nodes per row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Host Arrangement", meta = (ClampMin = "1", UIMin = "1"))
	int32 GridSize = 4;
};

/** Snapping of cluster nodes dragged in the Output Mapping view. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATOR_API FDisplayClusterNodeAlignmentSettings
{
	GENERATED_BODY()

	/** Distance, in pixels, at which edges snap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Node Alignment")
	int32 SnapProximity = 25;

	/** Gap, in pixels, kept between adjacent snapped edges. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Node Alignment")
	int32 AdjacentEdgesSnapPadding = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Node Alignment")
	bool bSnapAdjacentEdges = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Node Alignment")
	bool bSnapSameEdges = true;
};

/**
 * nDisplay Config Editor Output Mapping view preferences (Editor Preferences > Plugins > nDisplay Output Mapping), per
 * user and project. Open Output Mapping views read these values live. Script edits (edit_property, set_editor_property)
 * are saved to EditorPerProjectUserSettings.ini.
 */
UCLASS(MinimalAPI, config = EditorPerProjectUserSettings, BlueprintType)
class UDisplayClusterConfiguratorOutputMappingSettings : public UObject
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

	/**
	 * Moves the values that older Output Mapping views saved to the [nDisplay.OutputMapping] section of
	 * EditorPerProjectUserSettings.ini into this object, saves it and removes the old keys. Does nothing when the old
	 * keys aren't there. Called at module startup.
	 */
	UE_API static void MigrateLegacySettings();

public:
	UPROPERTY(config, EditAnywhere, Category = "Canvas", meta = (ShowOnlyInnerProperties))
	FDisplayClusterOutputMappingCanvasSettings CanvasSettings;

	UPROPERTY(config, EditAnywhere, Category = "Host Arrangement", meta = (ShowOnlyInnerProperties))
	FDisplayClusterHostArrangementSettings HostArrangementSettings;

	UPROPERTY(config, EditAnywhere, Category = "Node Alignment", meta = (ShowOnlyInnerProperties))
	FDisplayClusterNodeAlignmentSettings NodeAlignmentSettings;
};

#undef UE_API
