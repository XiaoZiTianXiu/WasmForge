// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryScript/MeshSpatialFunctions.h"
#include "Async/ParallelFor.h"
#include "UDynamicMesh.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "MeshQueries.h"
#include "Spatial/FastWinding.h"
#include "Selections/GeometrySelection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MeshSpatialFunctions)

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UGeometryScriptLibrary_MeshSpatial"


void UGeometryScriptLibrary_MeshSpatial::ResetBVH(FGeometryScriptDynamicMeshBVH& ResetBVH)
{
	ResetBVH.Spatial.Reset();
	ResetBVH.FWNTree.Reset();
}

UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::BuildBVHForMesh(
	UDynamicMesh* TargetMesh,
	FGeometryScriptDynamicMeshBVH& OutputBVH,
	UGeometryScriptDebug* Debug)
{
	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("BuildBVHForMesh_InvalidInput", "BuildBVHForMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	if (OutputBVH.Spatial.IsValid() == false)
	{
		OutputBVH.Spatial = MakeShared<FDynamicMeshAABBTree3>();
	}

	TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
	{
		OutputBVH.Spatial->SetMesh(&ReadMesh, true);
		OutputBVH.FWNTree = MakeShared<TFastWindingTree<FDynamicMesh3>>(OutputBVH.Spatial.Get(), true);
	});

	return TargetMesh;
}


UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::IsBVHValidForMesh(
	UDynamicMesh* TargetMesh,
	const FGeometryScriptDynamicMeshBVH& TestBVH,
	bool& bIsValid,
	UGeometryScriptDebug* Debug)
{
	bIsValid = false;
	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("IsBVHValidForMesh_InvalidInput", "IsBVHValidForMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	if (TestBVH.Spatial.IsValid())
	{
		TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
		{
			if (TestBVH.Spatial->GetMesh() == &ReadMesh)
			{
				bIsValid = TestBVH.Spatial->IsValid(false);
			}
		});
	}

	return TargetMesh;
}


UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::RebuildBVHForMesh(
	UDynamicMesh* TargetMesh,
	FGeometryScriptDynamicMeshBVH& UpdateBVH,
	bool bOnlyIfInvalid,
	UGeometryScriptDebug* Debug)
{
	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("RebuildBVHForMesh_InvalidInput", "RebuildBVHForMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	if (UpdateBVH.Spatial.IsValid() == false)
	{
		UpdateBVH.Spatial = MakeShared<FDynamicMeshAABBTree3>();
	}

	TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
	{
		if (bOnlyIfInvalid == false || UpdateBVH.Spatial->GetMesh() != &ReadMesh || UpdateBVH.Spatial->IsValid(false) == false)
		{
			UpdateBVH.Spatial->SetMesh(&ReadMesh, false);
			UpdateBVH.Spatial->Build();
			// FWNTree does not support rebuilding like this?
			UpdateBVH.FWNTree = MakeShared<TFastWindingTree<FDynamicMesh3>>(UpdateBVH.Spatial.Get(), true);
		}
	});

	return TargetMesh;
}



UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::FindNearestPointOnMesh(
	UDynamicMesh* TargetMesh,
	const FGeometryScriptDynamicMeshBVH& QueryBVH,
	FVector QueryPoint,
	FGeometryScriptSpatialQueryOptions Options,
	FGeometryScriptTrianglePoint& NearestResult,
	EGeometryScriptSearchOutcomePins& Outcome,
	UGeometryScriptDebug* Debug)
{
	Outcome = EGeometryScriptSearchOutcomePins::NotFound;
	NearestResult.bValid = false;
	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestPointOnMesh_InvalidInput", "FindNearestPointOnMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	bool bHaveValidBVH = false;
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
	{
		if (QueryBVH.Spatial.IsValid())
		{
			TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
			{
				if (QueryBVH.Spatial->GetMesh() == &ReadMesh && QueryBVH.Spatial->IsValid(Options.bAllowUnsafeModifiedQueries))
				{
					bHaveValidBVH = true;
					IMeshSpatial::FQueryOptions QueryOptions;
					QueryOptions.MaxDistance = (Options.MaxDistance == 0) ? TNumericLimits<float>::Max() : Options.MaxDistance;
					double NearDistSqr = 0;
					int NearestTID = QueryBVH.Spatial->FindNearestTriangle( (FVector3d)QueryPoint, NearDistSqr, QueryOptions);
					if (NearestTID >= 0)
					{
						Outcome = EGeometryScriptSearchOutcomePins::Found;
						FDistPoint3Triangle3d Distance = TMeshQueries<FDynamicMesh3>::TriangleDistance(ReadMesh, NearestTID, (FVector3d)QueryPoint);
						NearestResult.bValid = true;
						NearestResult.TriangleID = NearestTID;
						NearestResult.Position = (FVector)Distance.ClosestTrianglePoint;
						NearestResult.BaryCoords = (FVector)Distance.TriangleBaryCoords;
					}
				}
			});
		}
	});

	if (!bHaveValidBVH)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestPointOnMesh_InvalidBVH", "FindNearestPointOnMesh: QueryBVH is Invalid for this TargetMesh"));
	}

	return TargetMesh;
}


UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::FindNearestPointsOnMesh(
	UDynamicMesh* TargetMesh,
	const FGeometryScriptDynamicMeshBVH& QueryBVH,
	FGeometryScriptVectorList QueryPoints,
	FGeometryScriptSpatialQueryOptions Options,
	FGeometryScriptVectorList& NearestPositions,
	FGeometryScriptIndexList& NearestTriangleIDs,
	FGeometryScriptVectorList& NearestBaryCoords,
	int32& NumNotFound,
	UGeometryScriptDebug* Debug)
{
	NumNotFound = 0;
	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestPointsOnMesh_InvalidInput", "FindNearestPointsOnMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	// Keep input list pointer, so it's not cleared by below Reset() if the output list is a reference to the input
	TSharedPtr<TArray<FVector>> QueryPointsPtr = QueryPoints.List;
	const int32 NumPoints = QueryPointsPtr.IsValid() ? QueryPointsPtr->Num() : 0;

	NearestPositions.Reset(NumPoints);
	NearestTriangleIDs.Reset(EGeometryScriptIndexType::Triangle, NumPoints);
	NearestBaryCoords.Reset(NumPoints);

	if (NumPoints == 0)
	{
		UE::Geometry::AppendWarning(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestPointsOnMesh_EmptyList", "FindNearestPointsOnMesh: QueryPoints is empty"));
		return TargetMesh;
	}

	const TArray<FVector>& Points = *QueryPointsPtr;

	// Initialize output positions with input, so failed queries are left at input positions
	TArray<FVector>& Positions = *NearestPositions.List;
	Positions = Points;
	TArray<int32>& TriangleIDs = *NearestTriangleIDs.List;
	TriangleIDs.Init(INDEX_NONE, NumPoints);
	TArray<FVector>& BaryCoords = *NearestBaryCoords.List;
	BaryCoords.Init(FVector::ZeroVector, NumPoints);

	bool bHaveValidBVH = false;
	TargetMesh->ProcessMesh([&QueryBVH, &Options, &bHaveValidBVH, NumPoints, &Points, &Positions, &TriangleIDs, &BaryCoords]
		(const FDynamicMesh3& ReadMesh)
	{
		if (QueryBVH.Spatial.IsValid() == false || QueryBVH.Spatial->GetMesh() != &ReadMesh
			|| QueryBVH.Spatial->IsValid(Options.bAllowUnsafeModifiedQueries) == false)
		{
			return;
		}
		bHaveValidBVH = true;

		IMeshSpatial::FQueryOptions QueryOptions;
		QueryOptions.MaxDistance = (Options.MaxDistance == 0) ? TNumericLimits<double>::Max() : Options.MaxDistance;
		QueryOptions.bAllowUnsafeModifiedMeshQueries = Options.bAllowUnsafeModifiedQueries;

		ParallelFor(NumPoints, [&QueryBVH, &QueryOptions, &ReadMesh, &Points, &Positions, &TriangleIDs, &BaryCoords]
			(int32 Index)
		{
			const FVector3d QueryPoint = (FVector3d)Points[Index];
			double NearDistSqr = 0;
			int32 NearestTID = QueryBVH.Spatial->FindNearestTriangle(QueryPoint, NearDistSqr, QueryOptions);
			if (NearestTID >= 0)
			{
				FDistPoint3Triangle3d Distance = TMeshQueries<FDynamicMesh3>::TriangleDistance(ReadMesh, NearestTID, QueryPoint);
				Positions[Index] = (FVector)Distance.ClosestTrianglePoint;
				TriangleIDs[Index] = NearestTID;
				BaryCoords[Index] = (FVector)Distance.TriangleBaryCoords;
			}
		});
	});

	if (!bHaveValidBVH)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestPointsOnMesh_InvalidBVH", "FindNearestPointsOnMesh: QueryBVH is Invalid for this TargetMesh"));
	}

	for (int32 TriangleID : TriangleIDs)
	{
		NumNotFound += int32(TriangleID == INDEX_NONE);
	}

	return TargetMesh;
}




UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::FindNearestRayIntersectionWithMesh(
	UDynamicMesh* TargetMesh,
	UPARAM(ref) const FGeometryScriptDynamicMeshBVH& QueryBVH,
	FVector RayOrigin,
	FVector RayDirection,
	FGeometryScriptSpatialQueryOptions Options,
	FGeometryScriptRayHitResult& HitResult,
	EGeometryScriptSearchOutcomePins& Outcome,
	UGeometryScriptDebug* Debug)
{
	Outcome = EGeometryScriptSearchOutcomePins::NotFound;
	HitResult.bHit = false;

	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestRayIntersectionWithMesh_InvalidInput", "FindNearestRayIntersectionWithMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	bool bHaveValidBVH = false;
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
	{
		if (QueryBVH.Spatial.IsValid())
		{
			TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
			{
				if (QueryBVH.Spatial->GetMesh() == &ReadMesh && QueryBVH.Spatial->IsValid(Options.bAllowUnsafeModifiedQueries))
				{
					bHaveValidBVH = true;
					IMeshSpatial::FQueryOptions QueryOptions;
					QueryOptions.MaxDistance = (Options.MaxDistance == 0) ? TNumericLimits<float>::Max() : Options.MaxDistance;
					FRay3d Ray((FVector3d)RayOrigin, Normalized((FVector3d)RayDirection));
					double HitT = 0;
					int HitTID = INDEX_NONE;
					FVector3d HitBaryCoords = FVector3d::Zero();
					QueryBVH.Spatial->FindNearestHitTriangle(Ray, HitT, HitTID, HitBaryCoords, QueryOptions);
					if (HitTID >= 0)
					{
						Outcome = EGeometryScriptSearchOutcomePins::Found;
						HitResult.RayParameter = HitT;
						HitResult.bHit = true;
						HitResult.HitTriangleID = HitTID;
						HitResult.HitPosition = Ray.PointAt(HitT);
						HitResult.HitBaryCoords = (FVector)HitBaryCoords;
					}
				}
			});
		}
	});

	if (!bHaveValidBVH)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestRayIntersectionWithMesh_InvalidBVH", "FindNearestRayIntersectionWithMesh: QueryBVH is Invalid for this TargetMesh"));
	}

	return TargetMesh;
}


UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::FindNearestRayIntersectionsWithMesh(
	UDynamicMesh* TargetMesh,
	const FGeometryScriptDynamicMeshBVH& QueryBVH,
	FGeometryScriptVectorList RayOrigins,
	FGeometryScriptVectorList RayDirections,
	FGeometryScriptSpatialQueryOptions Options,
	FGeometryScriptVectorList& HitPositions,
	FGeometryScriptIndexList& HitTriangleIDs,
	FGeometryScriptScalarList& HitDistances,
	FGeometryScriptVectorList& HitBaryCoords,
	int32& NumMissed,
	bool bSearchBothDirections,
	UGeometryScriptDebug* Debug)
{
	NumMissed = 0;
	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestRayIntersectionsWithMesh_InvalidInput", "FindNearestRayIntersectionsWithMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	// Keep input list pointers, so they're not cleared by below Reset()s if the output lists are references to the inputs
	TSharedPtr<TArray<FVector>> OriginsPtr = RayOrigins.List;
	TSharedPtr<TArray<FVector>> DirectionsPtr = RayDirections.List;
	const int32 NumRays = OriginsPtr.IsValid() ? OriginsPtr->Num() : 0;
	const int32 NumDirections = DirectionsPtr.IsValid() ? DirectionsPtr->Num() : 0;

	HitPositions.Reset(NumRays);
	HitTriangleIDs.Reset(EGeometryScriptIndexType::Triangle, NumRays);
	HitDistances.Reset(NumRays);
	HitBaryCoords.Reset(NumRays);

	if (NumRays == 0)
	{
		UE::Geometry::AppendWarning(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestRayIntersectionsWithMesh_EmptyList", "FindNearestRayIntersectionsWithMesh: RayOrigins is empty"));
		return TargetMesh;
	}
	if (NumDirections != NumRays && NumDirections != 1)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestRayIntersectionsWithMesh_DirectionCount", "FindNearestRayIntersectionsWithMesh: RayDirections must have one entry per Ray Origin, or a single entry used by every ray"));
		return TargetMesh;
	}

	const TArray<FVector>& Origins = *OriginsPtr;
	const TArray<FVector>& Directions = *DirectionsPtr;

	// Initialize output positions with input, so ray misses are left at ray origins
	TArray<FVector>& Positions = *HitPositions.List;
	Positions = Origins;
	TArray<int32>& TriangleIDs = *HitTriangleIDs.List;
	TriangleIDs.Init(INDEX_NONE, NumRays);
	TArray<double>& Distances = *HitDistances.List;
	Distances.Init(0.0, NumRays);
	TArray<FVector>& BaryCoords = *HitBaryCoords.List;
	BaryCoords.Init(FVector::ZeroVector, NumRays);

	bool bHaveValidBVH = false;
	TargetMesh->ProcessMesh([&QueryBVH, &Options, &bHaveValidBVH, NumRays, NumDirections, bSearchBothDirections,
		&Origins, &Directions, &Positions, &TriangleIDs, &Distances, &BaryCoords](const FDynamicMesh3& ReadMesh)
	{
		if (QueryBVH.Spatial.IsValid() == false || QueryBVH.Spatial->GetMesh() != &ReadMesh
			|| QueryBVH.Spatial->IsValid(Options.bAllowUnsafeModifiedQueries) == false)
		{
			return;
		}
		bHaveValidBVH = true;

		IMeshSpatial::FQueryOptions QueryOptions;
		QueryOptions.MaxDistance = (Options.MaxDistance == 0) ? TNumericLimits<double>::Max() : Options.MaxDistance;
		QueryOptions.bAllowUnsafeModifiedMeshQueries = Options.bAllowUnsafeModifiedQueries;

		ParallelFor(NumRays, [&QueryBVH, &QueryOptions, NumDirections, bSearchBothDirections,
			&Origins, &Directions, &Positions, &TriangleIDs, &Distances, &BaryCoords](int32 Index)
		{
			// A direction too short to normalize has no ray to cast, so count it as a miss
			const FVector3d Direction = Normalized((FVector3d)Directions[(NumDirections == 1) ? 0 : Index], FMathd::ZeroTolerance);
			if (Direction.IsZero())
			{
				return;
			}
			const FVector3d Origin = (FVector3d)Origins[Index];

			double ForwardT = 0, BackwardT = 0;
			int32 ForwardTID = INDEX_NONE, BackwardTID = INDEX_NONE;
			FVector3d ForwardBary = FVector3d::Zero(), BackwardBary = FVector3d::Zero();
			QueryBVH.Spatial->FindNearestHitTriangle(FRay3d(Origin, Direction), ForwardT, ForwardTID, ForwardBary, QueryOptions);
			if (bSearchBothDirections)
			{
				QueryBVH.Spatial->FindNearestHitTriangle(FRay3d(Origin, -Direction), BackwardT, BackwardTID, BackwardBary, QueryOptions);
			}

			// Keep whichever hit is closest to the ray origin
			const bool bUseBackward = (ForwardTID < 0) || (BackwardTID >= 0 && BackwardT < ForwardT);
			const int32 HitTID = bUseBackward ? BackwardTID : ForwardTID;
			if (HitTID < 0)
			{
				return;
			}

			// Distances are reported along the ray that was cast, so negate for a hit behind the origin
			const double HitDistance = bUseBackward ? -BackwardT : ForwardT;
			Positions[Index] = (FVector)(Origin + HitDistance * Direction);
			TriangleIDs[Index] = HitTID;
			Distances[Index] = HitDistance;
			BaryCoords[Index] = (FVector)(bUseBackward ? BackwardBary : ForwardBary);
		});
	});

	if (!bHaveValidBVH)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("FindNearestRayIntersectionsWithMesh_InvalidBVH", "FindNearestRayIntersectionsWithMesh: QueryBVH is Invalid for this TargetMesh"));
	}

	for (int32 TriangleID : TriangleIDs)
	{
		NumMissed += int32(TriangleID == INDEX_NONE);
	}

	return TargetMesh;
}






UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::IsPointInsideMesh(
	UDynamicMesh* TargetMesh,
	UPARAM(ref) const FGeometryScriptDynamicMeshBVH& QueryBVH,
	FVector QueryPoint,
	FGeometryScriptSpatialQueryOptions Options,
	bool& bIsInside,
	EGeometryScriptContainmentOutcomePins& Outcome,
	UGeometryScriptDebug* Debug)
{
	Outcome = EGeometryScriptContainmentOutcomePins::Outside;
	bIsInside = false;

	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("IsPointInsideMesh_InvalidInput", "IsPointInsideMesh: TargetMesh is Null"));
		return TargetMesh;
	}

	bool bHaveValidBVH = false;
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
	{
		if (QueryBVH.Spatial.IsValid() && QueryBVH.FWNTree.IsValid())
		{
			TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
			{
				if (QueryBVH.Spatial->GetMesh() == &ReadMesh && QueryBVH.Spatial->IsValid(Options.bAllowUnsafeModifiedQueries))
				{
					bHaveValidBVH = true;
					bIsInside = QueryBVH.FWNTree->IsInside((FVector3d)QueryPoint, Options.WindingIsoThreshold);
					if (bIsInside)
					{
						Outcome = EGeometryScriptContainmentOutcomePins::Inside;
					}
				}
			});
		}
	});

	if (!bHaveValidBVH)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("IsPointInsideMesh_InvalidBVH", "IsPointInsideMesh: QueryBVH is Invalid for this TargetMesh"));
	}

	return TargetMesh;
}



UDynamicMesh* UGeometryScriptLibrary_MeshSpatial::SelectMeshElementsInBoxWithBVH(
	UDynamicMesh* TargetMesh,
	UPARAM(ref) const FGeometryScriptDynamicMeshBVH& QueryBVH,
	FBox QueryBox,
	FGeometryScriptSpatialQueryOptions Options,
	FGeometryScriptMeshSelection& SelectionOut,
	EGeometryScriptMeshSelectionType SelectionType,
	int MinNumTrianglePoints,
	UGeometryScriptDebug* Debug)
{
	MinNumTrianglePoints = FMath::Clamp(MinNumTrianglePoints, 1, 3);

	if (TargetMesh == nullptr)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("SelectMeshElementsInBoxWithBVH_InvalidInput", "SelectMeshElementsInBoxWithBVH: TargetMesh is Null"));
		return TargetMesh;
	}

	FAxisAlignedBox3d QueryBounds(QueryBox);
	IMeshSpatial::FQueryOptions QueryOptions;
	QueryOptions.MaxDistance = (Options.MaxDistance == 0) ? TNumericLimits<float>::Max() : Options.MaxDistance;

	FGeometrySelection GeoSelection;

	auto TriangleIntersectionTest = [](const FDynamicMesh3& Mesh, int32 TriangleID, const FAxisAlignedBox3d& Box, int MinNumTrianglePoints) -> bool
	{
		FIndex3i Tri = Mesh.GetTriangle(TriangleID);
		int NumContained =
			(Box.Contains(Mesh.GetVertex(Tri.A)) ? 1 : 0) +
			(Box.Contains(Mesh.GetVertex(Tri.B)) ? 1 : 0) +
			(Box.Contains(Mesh.GetVertex(Tri.C)) ? 1 : 0);
		return (NumContained >= MinNumTrianglePoints);
	};

	bool bHaveValidBVH = false;
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
	{
		if (QueryBVH.Spatial.IsValid())
		{
			TargetMesh->ProcessMesh([&](const FDynamicMesh3& ReadMesh)
			{
				if (QueryBVH.Spatial->GetMesh() == &ReadMesh && QueryBVH.Spatial->IsValid(Options.bAllowUnsafeModifiedQueries))
				{
					bHaveValidBVH = true;
					if (SelectionType == EGeometryScriptMeshSelectionType::Vertices)
					{
						GeoSelection.InitializeTypes(EGeometryElementType::Vertex, EGeometryTopologyType::Triangle);

						FDynamicMeshAABBTree3::FTreeTraversal Traversal;
						Traversal.NextBoxF = [QueryBounds](const FAxisAlignedBox3d& Box, int Depth) { return Box.Intersects(QueryBounds); };
						Traversal.NextTriangleF = [&ReadMesh,&GeoSelection,QueryBounds](int TriangleID) 
						{
							FIndex3i Tri = ReadMesh.GetTriangle(TriangleID);
							for (int32 k = 0; k < 3; ++k)
							{
								if ( QueryBounds.Contains( ReadMesh.GetVertex(Tri[k])) )
								{
									GeoSelection.Selection.Add(FGeoSelectionID::MeshVertex(Tri[k]).Encoded());
								}
							}
						};
						QueryBVH.Spatial->DoTraversal(Traversal, QueryOptions);
					}
					else if (SelectionType == EGeometryScriptMeshSelectionType::Triangles)
					{
						GeoSelection.InitializeTypes(EGeometryElementType::Face, EGeometryTopologyType::Triangle);
						FDynamicMeshAABBTree3::FTreeTraversal Traversal;
						Traversal.NextBoxF = [QueryBounds](const FAxisAlignedBox3d& Box, int Depth) { return Box.Intersects(QueryBounds); };
						Traversal.NextTriangleF = [&](int TriangleID) 
						{
							if (TriangleIntersectionTest(ReadMesh, TriangleID, QueryBounds, MinNumTrianglePoints))
							{
								GeoSelection.Selection.Add(FGeoSelectionID::MeshTriangle(TriangleID).Encoded());
							}
						};
						QueryBVH.Spatial->DoTraversal(Traversal, QueryOptions);
					}
					else if (SelectionType == EGeometryScriptMeshSelectionType::Edges)
					{
						int32 UseMinNumEdgePoints = FMath::Clamp(MinNumTrianglePoints, 1, 2);
						GeoSelection.InitializeTypes(EGeometryElementType::Edge, EGeometryTopologyType::Triangle);
						FDynamicMeshAABBTree3::FTreeTraversal Traversal;
						Traversal.NextBoxF = [QueryBounds](const FAxisAlignedBox3d& Box, int Depth) { return Box.Intersects(QueryBounds); };
						Traversal.NextTriangleF = [&ReadMesh, &GeoSelection, QueryBounds, UseMinNumEdgePoints](int TriangleID)
						{
							FIndex3i Tri = ReadMesh.GetTriangle(TriangleID);
							bool ContainsV[3]{};
							for (int32 k = 0; k < 3; ++k)
							{
								ContainsV[k] = QueryBounds.Contains(ReadMesh.GetVertex(Tri[k]));
							}
							for (int32 Idx = 0, PrevIdx = 2; Idx < 3; PrevIdx = Idx++)
							{
								int32 ContainCount = (int32)ContainsV[Idx] + (int32)ContainsV[PrevIdx];
								if (ContainCount >= UseMinNumEdgePoints)
								{
									GeoSelection.Selection.Add(FMeshTriEdgeID(TriangleID, PrevIdx).Encoded());
								}
							}
						};
						QueryBVH.Spatial->DoTraversal(Traversal, QueryOptions);
					}
					else if (SelectionType == EGeometryScriptMeshSelectionType::Polygroups)
					{
						TArray<int32> UniqueGroups;
						TArray<FIndex2i> GroupTriPairs;
						FDynamicMeshAABBTree3::FTreeTraversal Traversal;
						Traversal.NextBoxF = [QueryBounds](const FAxisAlignedBox3d& Box, int Depth) { return Box.Intersects(QueryBounds); };
						Traversal.NextTriangleF = [&](int TriangleID) 
						{
							if (TriangleIntersectionTest(ReadMesh, TriangleID, QueryBounds, MinNumTrianglePoints))
							{
								int32 GroupID = ReadMesh.GetTriangleGroup(TriangleID);
								if (UniqueGroups.Contains(GroupID) == false)
								{
									UniqueGroups.Add(GroupID);
									GroupTriPairs.Add(FIndex2i(TriangleID, GroupID));
								}
							}
						};
						QueryBVH.Spatial->DoTraversal(Traversal, QueryOptions);

						GeoSelection.InitializeTypes(EGeometryElementType::Face, EGeometryTopologyType::Polygroup);
						for (FIndex2i Pair : GroupTriPairs)
						{
							GeoSelection.Selection.Add(FGeoSelectionID::GroupFace(Pair.A, Pair.B).Encoded());
						}
					}
				}
			});
		}

	});

	if (!bHaveValidBVH)
	{
		UE::Geometry::AppendError(Debug, EGeometryScriptErrorType::InvalidInputs, LOCTEXT("SelectMeshElementsInBoxWithBVH_InvalidBVH", "SelectMeshElementsInBoxWithBVH: QueryBVH is Invalid for this TargetMesh"));
	}

	SelectionOut.SetSelection(MoveTemp(GeoSelection));


	return TargetMesh;
}



#undef LOCTEXT_NAMESPACE

