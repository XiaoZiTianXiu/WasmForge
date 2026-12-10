// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGContext.h"
#include "PCGSettings.h"
#include "Elements/PCGTimeSlicedElementBase.h"

#include "PCGConcaveHull.generated.h"

/**
* Algorithm based on "A New Concave Hull Algorithm and Concaveness Measure for n-dimensional Datasets", 2012 by Jin-Seo Park and Se-Jong Oh.
* - Start from the Convex Hull. By construction all the points that are not in the hull are inner points
* - Copy the Convex Hull into the Concave Hull list
* - For each edge on the Concave Hull:
*   * Find candidate points, not on the hull that are the closest to the current edge.
*   * Those candidates should be closer to the current edge than the previous and next edge.
*   * To iterate on those points, we use the octree for a local search, with the bounds expanding until we find candidates or have seen all points.
* - If no candidates are found, go to the next edge
* - Sort the candidates by distance to the edge, closest first
* - For each candidate, do an intersection test with the concave hull, a valid candidate can't cross the existing hull.
* - If no candidate is valid, go to the next edge
* - If a candidate is valid, check if the ratio between the edge length and the candidate distance to the edge is above a threshold (fitness value). 
*   If so insert it in place in the hull, effectively breaking the current edge in 2, with this candidate as the common vertex.
* 
* Possible improvements:
* - Indices are added in place in the array which is wasteful, building the array iteratively or pushing the added edges to the end (then sort) might be more efficient
* - Intersection with the hull can be expensive, maybe we could have parked threads that could do the test in parallel.
*/

/**
 * Return the concave hull of a set of points on the XY plane.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural))
class UPCGConcaveHullSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("FindConcaveHull")); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGConcaveHullElement", "NodeTitle", "Find Concave Hull 2D"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGConcaveHullElement", "NodeTooltip", "Return the concave hull of a set of points on the XY plane."); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
	//~End UPCGSettings interface

public:
	/**
	 * Parameter to indicate how "fit" the concave hull must be to the data set. The lower the value, the fitter it will be.
	 * A high value should yield the convex hull.
	 * More technically, this is a threshold to indicate if we should consider a point to be added to the hull.
	 * If the result of (edge length) / (point distance to edge) is bigger than the "fitness" threshold, it will add the point to the hull.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ClampMin = "0.0", PCG_Overridable))
	double Fitness = 1.0;
};

namespace PCGConcaveHullElement
{
	struct IterationState
	{
		const UPCGBasePointData* InputData = nullptr;
		int32 OutputDataIndex = INDEX_NONE;
		TArray<FVector> PointsPositions;
		TArray<int32> ConcaveHullIndices;
		int32 ConcaveIndex = 0;
		bool bPointsGathered = false;
		bool bConcaveHullIsInitialized = false;
	};
}

class FPCGConcaveHullElement : public TPCGTimeSlicedElementBase<PCGTimeSlice::FEmptyStruct, PCGConcaveHullElement::IterationState>
{
protected:
	virtual bool PrepareDataInternal(FPCGContext* Context) const override;
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
	virtual EPCGElementExecutionLoopMode ExecutionLoopMode(const UPCGSettings* Settings) const override { return EPCGElementExecutionLoopMode::SinglePrimaryPin; }
	virtual bool SupportsBasePointDataInputs(FPCGContext* InContext) const override { return true; }
};
