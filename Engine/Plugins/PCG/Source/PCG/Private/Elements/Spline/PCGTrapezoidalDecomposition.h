// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGSettings.h"

#include "PCGTrapezoidalDecomposition.generated.h"

/** Which world axis the (essentially flat) input spline lies perpendicular to. */
UENUM()
enum class EPCGTrapezoidProjectionAxis : uint8
{
	/** Use the world axis with the smallest spline bounds extent as the flat axis. */
	Auto,
	X,
	Y,
	Z,
};

/** How the local 2D basis used by the decomposition is oriented within the flat plane. */
UENUM()
enum class EPCGTrapezoidLocalOrientation : uint8
{
	/** Use the two non-flat world axes directly as the local U/V axes. */
	WorldAxes,
	/** Align local X to the longest edge of the spline's in-plane minimum-area bounding box. */
	OrientedBounds,
};

/**
 * Decomposes a closed, planar spline or 2D polygon (holes supported) into unit right-angled triangles and 
 * rectangles via vertical-strip (trapezoidal) decomposition.
 * Outputs the original data and a point per decomposed shape 
 * (transform scale carries the shape size; ShapeType attribute: 0 none, 1 triangle, 2 rectangle).
 * Assumes a simple, non-self-intersecting boundary (and holes strictly inside it); self-intersecting input may leave gaps.
 */
UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Procedural))
class UPCGTrapezoidalDecompositionSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override;
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif
	
	virtual bool HasDynamicPins() const override { return true; };
	virtual FPCGDataTypeIdentifier GetCurrentPinTypesID(const UPCGPin* InPin) const;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
	//~End UPCGSettings interface

public:
	/** Which world axis the flat spline lies perpendicular to. Auto picks the smallest bounds extent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta = (PCG_Overridable))
	EPCGTrapezoidProjectionAxis ProjectionAxis = EPCGTrapezoidProjectionAxis::Auto;

	/** How the local 2D basis is oriented within the flat plane. OrientedBounds typically yields fewer shapes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta = (PCG_Overridable))
	EPCGTrapezoidLocalOrientation LocalOrientation = EPCGTrapezoidLocalOrientation::WorldAxes;

	/** Extra samples inserted along each spline segment before decomposing. 0 uses the control points directly (exact for linear splines). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta = (PCG_Overridable, ClampMin = "0"))
	int32 SubdivisionsPerSegment = 0;

	/** Name of the int32 attribute written to each output point (0 = none, 1 = triangle, 2 = rectangle). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta = (PCG_Overridable))
	FName ShapeTypeAttributeName = TEXT("ShapeType");

	/** 
	 * Side length, in Unreal units, of the unscaled spawn assets along each leg.
	 * Each output point's transform scale is its leg length divided by this, so a corner-pivoted asset of this size fills its tile.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta = (PCG_Overridable, ClampMin = "0.0001"))
	double UnitMeshSize = 100.0;
	
#if WITH_EDITORONLY_DATA
	/** For debug proposes, do a sanity check at the end of the execution. (Editor Only) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Debug")
	bool bAreaSanityCheck = false;
#endif // WITH_EDITORONLY_DATA
};

class FPCGTrapezoidalDecompositionElement : public IPCGElement
{
protected:
	virtual bool ExecuteInternal(FPCGContext* InContext) const override;
	virtual EPCGElementExecutionLoopMode ExecutionLoopMode(const UPCGSettings* Settings) const override { return EPCGElementExecutionLoopMode::SinglePrimaryPin; }
};
