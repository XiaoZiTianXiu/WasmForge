// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGSettings.h"
#include "Elements/PCGTimeSlicedElementBase.h"

#include "Math/Box.h"
#include "Templates/SharedPointer.h"

#include "PCGNavigationMeshSampler.generated.h"

class UPCGBasePointData;
class UPCGSpatialData;

namespace PCGNavigationMeshSampler
{
	/** Navmesh geometry snapshot and intermediate buffers. Defined in the .cpp to keep NavigationSystem types out of this header. */
	struct FWorkingData;

	/** Only GatherTiles touches the navmesh and must run on the game thread; every later phase runs on worker threads. */
	enum class EPhase : uint8
	{
		GatherTiles = 0,
		BuildIslands,
		BuildEdgeGrid,
		CountSamples,
		SamplePoints,
		WriteAttributes,
		Done
	};

	struct FExecState
	{
		double PointsPerSquareMeter = 0.25;
		double CustomAgentRadius = 0.0;
		double ConnectivityMargin = 5000.0;
		double MaxEdgeSearchDistance = 2000.0;
		double VerticalEdgeTolerance = 150.0;
		bool bAlignToNavMesh = false;
		bool bComputeIslands = true;
		bool bComputeEdgeDirection = false;
		bool bUnbounded = false;
		int32 Seed = 0;

		/** Shape network from the Bounding Shape pin, falling back to the execution source's own data. Null when unbounded. */
		const UPCGSpatialData* BoundingShape = nullptr;
		FBox GridBounds = FBox(EForceInit::ForceInit);
	};

	struct FIterState
	{
		EPhase Phase = EPhase::GatherTiles;
		TSharedPtr<FWorkingData> WorkingData;
		UPCGBasePointData* OutputData = nullptr;
	};
}

/**
 * Samples points on the walkable polygons of the world's default Recast navmesh within the bounds, and
 * optionally labels connected walkable islands and measures distance/direction to the navmesh boundary.
 */
UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Procedural))
class UPCGNavigationMeshSamplerSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("NavigationMeshSampler")); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGNavigationMeshSamplerSettings", "NodeTitle", "Navigation Mesh Sampler"); }
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Sampler; }
	virtual bool IsPinUsedByNodeExecution(const UPCGPin* InPin) const override;
#endif
	virtual bool UseSeed() const override { return true; }
	// An unwired Bounding Shape pin means "use the execution source bounds", so the node must still execute.
	virtual bool CanCullTaskIfUnwired() const override { return false; }

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
	//~End UPCGSettings interface

public:
	/** Density of generated points, per square meter of walkable navmesh surface. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, meta = (ClampMin = "0.0", PCG_Overridable))
	double PointsPerSquareMeter = 0.25;

	/**
	 * Total agent radius to fit, in centimeters. Only the surplus over the navmesh's own agent radius erodes
	 * the sampling domain; at or below it, points reach the navmesh border.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, meta = (ClampMin = "0.0", PCG_Overridable))
	double CustomAgentRadius = 0.0;

	/** Align each point's rotation to the navmesh surface normal instead of identity. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, meta = (PCG_Overridable))
	bool bAlignToNavMesh = false;

	/** Sample the entire navmesh, ignoring both the Bounding Shape input and the execution source bounds. May generate a lot of points. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, meta = (PCG_Overridable))
	bool bUnbounded = false;

	/**
	 * Emit NavIslandID and NavIslandArea. Islands are regions connected by shared navmesh edges; off-mesh links
	 * do not connect them. NavIslandID follows gather order and changes when the bounds move, so prefer
	 * filtering on NavIslandArea. This is the most expensive option of the node.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings|Connectivity", meta = (PCG_Overridable))
	bool bComputeIslands = true;

	/**
	 * Connectivity is evaluated this far beyond the sampling bounds, in centimeters, so an island connected
	 * outside the bounds is not split and its area is not under-reported. Margin triangles are never sampled.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings|Connectivity", meta = (ClampMin = "0.0", EditCondition = "bComputeIslands", PCG_Overridable))
	double ConnectivityMargin = 5000.0;

	/**
	 * Emit NavEdgeDirection: a normalized horizontal vector from each point toward the nearest navmesh
	 * boundary, or zero when none is within MaxEdgeSearchDistance.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings|Edge Distance", meta = (PCG_Overridable))
	bool bComputeEdgeDirection = false;

	/**
	 * Cap on the boundary search, in centimeters. Points with no boundary in range report this value.
	 * Also sets the acceleration grid cell size.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings|Edge Distance", meta = (ClampMin = "1.0", PCG_Overridable))
	double MaxEdgeSearchDistance = 2000.0;

	/** Boundary edges beyond this vertical offset are ignored, so floors above/below do not interfere. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings|Edge Distance", AdvancedDisplay, meta = (ClampMin = "1.0", PCG_Overridable))
	double VerticalEdgeTolerance = 150.0;
};

class FPCGNavigationMeshSamplerElement final : public TPCGTimeSlicedElementBase<PCGNavigationMeshSampler::FExecState, PCGNavigationMeshSampler::FIterState>
{
public:
	// Output depends on live navmesh state, which the settings CRC cannot capture.
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* InContext) const override;

protected:
	virtual bool PrepareDataInternal(FPCGContext* InContext) const override;
	virtual bool ExecuteInternal(FPCGContext* InContext) const override;
};
