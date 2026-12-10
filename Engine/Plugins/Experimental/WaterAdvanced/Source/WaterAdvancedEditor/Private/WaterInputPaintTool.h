// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InteractiveToolBuilder.h"
#include "BaseTools/BaseBrushTool.h"
#include "ShallowWaterRiverActor.h" // EWaterInputPaintChannel
#include "WaterInputPaintTool.generated.h"

class UShallowWaterRiverComponent;

/** Builds the input-paint tool for the selected ShallowWaterRiver actor. */
UCLASS()
class UWaterInputPaintToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

public:
	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};

/**
 * Channel + action settings for the input-paint tool. Brush size/strength/falloff live on the inherited
 * UBrushBaseProperties (UBaseBrushTool::BrushProperties); this set only adds what's specific to water input
 * painting.
 */
UCLASS()
class UWaterInputPaintToolProperties : public UInteractiveToolPropertySet
{
	GENERATED_BODY()

public:
	/** Which field the brush writes: sim canvas R=Acceleration / G=Drag / B=Sink, or the material canvas (NormalMask). */
	UPROPERTY(EditAnywhere, Category = "Channel")
	EWaterInputPaintChannel Channel = EWaterInputPaintChannel::Acceleration;

	/** Clear the canvas that owns the active channel. */
	UFUNCTION(CallInEditor, Category = "Actions")
	void ClearActiveChannel();

	TWeakObjectPtr<class UWaterInputPaintTool> OwningTool;
};

/**
 * Editor brush tool that paints onto a ShallowWaterRiver's water surface. Built on UBaseBrushTool, so it
 * inherits the standard brush radius/strength/falloff property set, the brush-stamp ring indicator (hover
 * preview), the [ ] resize + "B"-drag adjust hotkeys, and Shift/Ctrl modifier tracking.
 *
 * The water surface is only the trace target: each stamp is written by WORLD position into a world-aligned
 * top-down canvas on the component (UV = (worldXY - Origin)/WorldSize), so it is independent of the spline
 * meshes' own UVs and survives mesh regeneration. Hold Shift to erase (drive the active channel toward 0).
 */
UCLASS()
class UWaterInputPaintTool : public UBaseBrushTool
{
	GENERATED_BODY()

public:
	void SetTargetComponent(UShallowWaterRiverComponent* InComponent) { TargetComponent = InComponent; }

	// UInteractiveTool
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;

	// UMeshSurfacePointTool: route the brush hit-test (used for both stamping and the hover indicator) to the
	// water surface instead of a mesh ToolTarget. Returning false outside the river's water/sim region both
	// declines the click (so the viewport navigates) and hides the brush indicator there.
	virtual bool HitTest(const FRay& Ray, FHitResult& OutHit) override;

	// UMeshSurfacePointTool drag callbacks (base routes click-drag through these and keeps LastBrushStamp /
	// the indicator updated; we add the actual stamping).
	virtual void OnBeginDrag(const FRay& Ray) override;
	virtual void OnUpdateDrag(const FRay& Ray) override;

	// Button forwarder from the property set.
	void ClearActiveChannel();

protected:
	// UBaseBrushTool: estimate target size so relative brush sizing scales sensibly (we use bSpecifyRadius,
	// so this mainly feeds the size-range bookkeeping).
	virtual double EstimateMaximumTargetDimension() override;

	UPROPERTY()
	TObjectPtr<UWaterInputPaintToolProperties> Properties;

	UPROPERTY()
	TWeakObjectPtr<UShallowWaterRiverComponent> TargetComponent;

	/** Tracks the property-set channel so OnTick can push channel changes to the live preview. */
	EWaterInputPaintChannel LastPreviewChannel = EWaterInputPaintChannel::Acceleration;

	/** Object-channel line trace to the river's water surface. Returns the world hit point; no region check
	 *  (that is ComputeCanvasUV's job). False if the ray misses this river's water collision. */
	bool TraceToWater(const FRay& Ray, FVector& OutWorldPoint) const;

	/** Map a world point to the canvas UV (region centre convention). False if outside the [0,1] sim region. */
	bool ComputeCanvasUV(const FVector& WorldPoint, FVector2D& OutUV) const;

	/** Trace + stamp at the ray using the inherited brush radius/strength and Shift = erase. */
	void StampAlongRay(const FRay& Ray);
};
