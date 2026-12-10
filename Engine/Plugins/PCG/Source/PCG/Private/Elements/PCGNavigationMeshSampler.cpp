// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/PCGNavigationMeshSampler.h"

#include "Elements/PCGSurfaceSampler.h"

#include "PCGCommon.h"
#include "PCGContext.h"
#include "PCGGraphExecutionStateInterface.h"
#include "PCGPin.h"
#include "PCGPoint.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGSpatialData.h"
#include "Helpers/PCGAsync.h"
#include "Helpers/PCGHelpers.h"
#include "Helpers/PCGSettingsHelpers.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Utils/PCGLogErrors.h"

#include "Algo/BinarySearch.h"
#include "Math/RandomStream.h"
#include "Math/RotationMatrix.h"

#if WITH_RECAST
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "Util/SizedDisjointSet.h"
#include "VectorUtil.h"
#include <atomic>
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGNavigationMeshSampler)

#define LOCTEXT_NAMESPACE "PCGNavigationMeshSamplerElement"

namespace PCGNavigationMeshSamplerConstants
{
	const FName NavAreaAttributeName = TEXT("NavArea");
	const FName NavIslandIdAttributeName = TEXT("NavIslandID");
	const FName NavIslandAreaAttributeName = TEXT("NavIslandArea");
	const FName NavEdgeDistanceAttributeName = TEXT("NavEdgeDistance");
	const FName NavEdgeDirectionAttributeName = TEXT("NavEdgeDirection");
}

namespace PCGNavigationMeshSampler
{
#if WITH_RECAST
	/** A boundary segment of the walkable navmesh surface. */
	struct FBorderEdge
	{
		FVector Start = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
	};

	struct FNavTriangle
	{
		FVector A = FVector::ZeroVector;
		FVector B = FVector::ZeroVector;
		FVector C = FVector::ZeroVector;
		int32 AreaId = 0;

		/** False for triangles outside the sampling bounds (connectivity margin): they take part in island labeling and area but are never sampled. */
		bool bInSampleBounds = true;
	};

	/** Uniform 2D hash grid over boundary edges, with cells sized to the search radius so a query only inspects its neighborhood. */
	class FBorderEdgeGrid
	{
	public:
		void Initialize(TArray<FBorderEdge>&& InEdges, const double InSearchRadius)
		{
			Edges = MoveTemp(InEdges);
			CellSize = FMath::Max(InSearchRadius, 100.0);
		}

		int32 NumEdges() const
		{
			return Edges.Num();
		}

		void AddEdgesToCells(const int32 StartIndex, const int32 Count)
		{
			for (int32 EdgeIndex = StartIndex; EdgeIndex < StartIndex + Count; ++EdgeIndex)
			{
				const FBorderEdge& Edge = Edges[EdgeIndex];
				const FIntPoint MinCell = ToCell(FVector::Min(Edge.Start, Edge.End));
				const FIntPoint MaxCell = ToCell(FVector::Max(Edge.Start, Edge.End));

				for (int32 X = MinCell.X; X <= MaxCell.X; ++X)
				{
					for (int32 Y = MinCell.Y; Y <= MaxCell.Y; ++Y)
					{
						Cells.FindOrAdd(FIntPoint(X, Y)).Add(EdgeIndex);
					}
				}
			}
		}

		/** Finds the nearest boundary within MaxDistance. Returns false when nothing is in range, leaving the outputs untouched. */
		bool FindNearest(const FVector& Position, const double MaxDistance, const double VerticalTolerance, double& OutDistance, FVector& OutClosestPoint) const
		{
			double BestDistanceSquared = MaxDistance * MaxDistance;
			FVector BestPoint = FVector::ZeroVector;
			bool bFound = false;

			const FIntPoint CenterCell = ToCell(Position);
			const int32 CellRadius = FMath::CeilToInt(MaxDistance / CellSize);

			for (int32 X = CenterCell.X - CellRadius; X <= CenterCell.X + CellRadius; ++X)
			{
				for (int32 Y = CenterCell.Y - CellRadius; Y <= CenterCell.Y + CellRadius; ++Y)
				{
					const TArray<int32>* CellEdges = Cells.Find(FIntPoint(X, Y));
					if (CellEdges == nullptr)
					{
						continue;
					}

					for (const int32 EdgeIndex : *CellEdges)
					{
						const FBorderEdge& Edge = Edges[EdgeIndex];

						// Reject edges belonging to another storey before measuring.
						const double EdgeMinZ = FMath::Min(Edge.Start.Z, Edge.End.Z);
						const double EdgeMaxZ = FMath::Max(Edge.Start.Z, Edge.End.Z);
						if (Position.Z < EdgeMinZ - VerticalTolerance || Position.Z > EdgeMaxZ + VerticalTolerance)
						{
							continue;
						}

						FVector ClosestPoint = FVector::ZeroVector;
						const double DistanceSquared = ClosestPointSquared2D(Position, Edge.Start, Edge.End, ClosestPoint);
						// A sloped edge can span the sample's height overall yet pass far above or below it at the closest point.
						if (DistanceSquared < BestDistanceSquared && FMath::Abs(ClosestPoint.Z - Position.Z) <= VerticalTolerance)
						{
							BestDistanceSquared = DistanceSquared;
							BestPoint = ClosestPoint;
							bFound = true;
						}
					}
				}
			}

			if (bFound)
			{
				OutDistance = FMath::Sqrt(BestDistanceSquared);
				OutClosestPoint = BestPoint;
			}

			return bFound;
		}

	private:
		FIntPoint ToCell(const FVector& Position) const
		{
			return FIntPoint(FMath::FloorToInt(Position.X / CellSize), FMath::FloorToInt(Position.Y / CellSize));
		}

		/** Returns the squared horizontal distance to the segment, and the segment point at that horizontal projection. */
		static double ClosestPointSquared2D(const FVector& Position, const FVector& Start, const FVector& End, FVector& OutClosestPoint)
		{
			const FVector2D P(Position.X, Position.Y);
			const FVector2D SegmentStart(Start.X, Start.Y);
			const FVector2D Segment = FVector2D(End.X, End.Y) - SegmentStart;
			const double SegmentLengthSquared = Segment.SizeSquared();
			const double T = SegmentLengthSquared > UE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(P - SegmentStart, Segment) / SegmentLengthSquared, 0.0, 1.0) : 0.0;
			OutClosestPoint = FMath::Lerp(Start, End, T);
			return FVector2D::DistSquared(P, FVector2D(OutClosestPoint.X, OutClosestPoint.Y));
		}

		TArray<FBorderEdge> Edges;
		TMap<FIntPoint, TArray<int32>> Cells;
		double CellSize = 100.0;
	};

	struct FWorkingData
	{
		TWeakObjectPtr<ARecastNavMesh> NavMesh;
		TArray<FNavTileRef> TileRefs;

		double NavMeshAgentRadius = 0.0;
		double ExtraRadius = 0.0;
		double EffectiveMaxSearchDistance = 0.0;
		/** Where points may be emitted: the bounding shape bounds, or the whole navmesh when unbounded. */
		FBox SampleBounds = FBox(EForceInit::ForceInit);
		FBox EdgeBounds = FBox(EForceInit::ForceInit);
		FBox IslandBounds = FBox(EForceInit::ForceInit);
		FBox GatherBounds = FBox(EForceInit::ForceInit);

		TArray<FBorderEdge> BorderEdges;
		TArray<FNavTriangle> Triangles;

		int32 TileCursor = 0;
		int32 WeldCursor = 0;
		int32 LabelCursor = 0;
		int32 EdgeCursor = 0;
		int32 CountCursor = 0;
		int64 RunningSampleCount = 0;

		bool bIslandStructuresInitialized = false;
		TMap<FIntVector, int32> WeldedVertices;
		TMap<uint64, int32> FirstTriangleByEdge;
		UE::Geometry::FSizedDisjointSet UnionFind;
		TMap<int32, int32> IslandIdsByRoot;
		TArray<double> IslandAreas;
		TArray<int32> TriangleIslandIds;

		FBorderEdgeGrid EdgeGrid;

		/** Prefix sums over per-triangle sample counts; Num == Triangles.Num() + 1. */
		TArray<int32> SampleStartPerTriangle;
		int32 TotalSampleCount = 0;

		/** Per-point attribute values, written and compacted alongside the output point ranges. */
		TArray<int32> AreaIds;
		TArray<double> EdgeDistances;
		TArray<FVector> EdgeDirections;
		TArray<int32> IslandIds;

		int32 TilesGathered = 0;
		std::atomic<int32> RejectedByBounds{0};
		std::atomic<int32> RejectedByRadius{0};
		std::atomic<int32> CappedCount{0};
	};

	static ARecastNavMesh* FindRecastNavMesh(UWorld* World)
	{
		if (UNavigationSystemV1* NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
		{
			if (ARecastNavMesh* DefaultNavMesh = Cast<ARecastNavMesh>(NavigationSystem->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)))
			{
				return DefaultNavMesh;
			}
		}

		const TActorIterator<ARecastNavMesh> It(World);
		return It ? *It : nullptr;
	}
#else // WITH_RECAST
	struct FWorkingData
	{
	};
#endif // WITH_RECAST
}

namespace PCGNavigationMeshSamplerHelpers
{
	using ContextType = FPCGNavigationMeshSamplerElement::ContextType;
	using ExecStateType = FPCGNavigationMeshSamplerElement::ExecStateType;
	using IterStateType = FPCGNavigationMeshSamplerElement::IterStateType;

	EPCGTimeSliceInitResult InitializePerExecutionData(ContextType* Context, ExecStateType& OutState)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FPCGNavigationMeshSamplerElement::InitializePerExecutionData);

		check(Context);

#if !WITH_RECAST
		PCGLog::LogErrorOnGraph(LOCTEXT("NoRecastSupport", "Navigation Mesh Sampler requires Recast navmesh support, which is not compiled in this build."), Context);
		return EPCGTimeSliceInitResult::AbortExecution;
#else
		const UPCGNavigationMeshSamplerSettings* Settings = Context->GetInputSettings<UPCGNavigationMeshSamplerSettings>();
		check(Settings);

		IPCGGraphExecutionSource* ExecutionSource = Context->ExecutionSource.Get();
		UWorld* World = ExecutionSource ? ExecutionSource->GetExecutionState().GetWorld() : nullptr;
		if (!World)
		{
			PCGLog::LogWarningOnGraph(LOCTEXT("NoWorld", "Skipped - no world to sample."), Context);
			return EPCGTimeSliceInitResult::NoOperation;
		}

		if (!Settings->bUnbounded)
		{
			bool bUnionWasCreated = false;
			OutState.BoundingShape = PCGSettingsHelpers::ComputeBoundingShape(Context, PCGSurfaceSamplerConstants::BoundingShapeLabel, bUnionWasCreated);
			if (OutState.BoundingShape && bUnionWasCreated)
			{
				Context->TrackObject(OutState.BoundingShape);
			}

			OutState.GridBounds = OutState.BoundingShape ? OutState.BoundingShape->GetBounds() : FBox(EForceInit::ForceInit);
			if (!OutState.GridBounds.IsValid)
			{
				PCGLog::LogWarningOnGraph(LOCTEXT("NoBounds", "Skipped - the bounding shape has no valid bounds; nothing to sample."), Context);
				return EPCGTimeSliceInitResult::NoOperation;
			}
		}
		else if (Context->InputData.GetInputsByPin(PCGSurfaceSamplerConstants::BoundingShapeLabel).Num() > 0)
		{
			PCGE_LOG_C(Verbose, LogOnly, Context, LOCTEXT("BoundsIgnored", "The Bounding Shape input will be ignored because the Unbounded option is enabled."));
		}

		OutState.PointsPerSquareMeter = FMath::Max(0.0, Settings->PointsPerSquareMeter);
		OutState.CustomAgentRadius = FMath::Max(0.0, Settings->CustomAgentRadius);
		OutState.ConnectivityMargin = FMath::Max(0.0, Settings->ConnectivityMargin);
		OutState.MaxEdgeSearchDistance = FMath::Max(1.0, Settings->MaxEdgeSearchDistance);
		OutState.VerticalEdgeTolerance = FMath::Max(1.0, Settings->VerticalEdgeTolerance);
		OutState.bAlignToNavMesh = Settings->bAlignToNavMesh;
		OutState.bComputeIslands = Settings->bComputeIslands;
		OutState.bComputeEdgeDirection = Settings->bComputeEdgeDirection;
		OutState.bUnbounded = Settings->bUnbounded;
		OutState.Seed = Context->GetSeed();

		return EPCGTimeSliceInitResult::Success;
#endif // !WITH_RECAST
	}

	EPCGTimeSliceInitResult InitializePerIterationData(ContextType* Context, IterStateType& OutState, const ExecStateType& ExecState)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FPCGNavigationMeshSamplerElement::InitializePerIterationData);

#if WITH_RECAST
		using namespace PCGNavigationMeshSampler;

		IPCGGraphExecutionSource* ExecutionSource = Context->ExecutionSource.Get();
		UWorld* World = ExecutionSource ? ExecutionSource->GetExecutionState().GetWorld() : nullptr;
		ARecastNavMesh* NavMesh = World ? FindRecastNavMesh(World) : nullptr;
		if (!NavMesh)
		{
			PCGLog::LogWarningOnGraph(LOCTEXT("NoNavMesh", "Skipped - no Recast navmesh found in the world. Build navigation before sampling."), Context);
			return EPCGTimeSliceInitResult::NoOperation;
		}

		TSharedPtr<FWorkingData> Data = MakeShared<FWorkingData>();
		Data->NavMesh = NavMesh;
		Data->NavMeshAgentRadius = NavMesh->AgentRadius;
		Data->ExtraRadius = FMath::Max(0.0, ExecState.CustomAgentRadius - NavMesh->AgentRadius);
		Data->EffectiveMaxSearchDistance = FMath::Max(ExecState.MaxEdgeSearchDistance, Data->ExtraRadius);
		if (Data->EffectiveMaxSearchDistance > ExecState.MaxEdgeSearchDistance)
		{
			PCGLog::LogWarningOnGraph(FText::Format(
				LOCTEXT("ExpandedEdgeSearch", "CustomAgentRadius requires a {0} cm edge search, exceeding MaxEdgeSearchDistance ({1} cm). The internal search distance was expanded, which may increase generation cost."),
				Data->EffectiveMaxSearchDistance, ExecState.MaxEdgeSearchDistance), Context);
		}

		Data->SampleBounds = ExecState.bUnbounded ? NavMesh->GetNavMeshBounds() : ExecState.GridBounds;
		if (!Data->SampleBounds.IsValid)
		{
			PCGLog::LogWarningOnGraph(LOCTEXT("NoNavMeshBounds", "Skipped - the navmesh has no valid bounds; nothing to sample."), Context);
			return EPCGTimeSliceInitResult::NoOperation;
		}

		// EdgeBounds only needs the search radius (farther edges can never win FindNearest). IslandBounds stays
		// Z-wide on purpose: ramps leaving the volume vertically are still connected, and the 3D weld keeps
		// separate floors apart.
		Data->EdgeBounds = Data->SampleBounds.ExpandBy(FVector(Data->EffectiveMaxSearchDistance, Data->EffectiveMaxSearchDistance, ExecState.VerticalEdgeTolerance));
		Data->IslandBounds = ExecState.bComputeIslands ? Data->SampleBounds.ExpandBy(ExecState.ConnectivityMargin) : Data->SampleBounds;
		Data->GatherBounds = Data->EdgeBounds + Data->IslandBounds;

		NavMesh->GetAllNavMeshTiles(Data->TileRefs);

		OutState.WorkingData = MoveTemp(Data);
		OutState.OutputData = FPCGContext::NewPointData_AnyThread(Context);

		// Assigning the output here prevents the need to root it.
		Context->OutputData.TaggedData.Emplace_GetRef().Data = OutState.OutputData;

		return EPCGTimeSliceInitResult::Success;
#else
		return EPCGTimeSliceInitResult::AbortExecution;
#endif // WITH_RECAST
	}

#if WITH_RECAST
	constexpr int32 TilesPerSlice = 4;
	constexpr int32 TrianglesPerSlice = 8192;
	constexpr int32 EdgesPerSlice = 4096;

	void GatherTilesChunk(ContextType* Context, const ExecStateType& ExecState, IterStateType& IterState)
	{
		using namespace PCGNavigationMeshSampler;
		FWorkingData& Data = *IterState.WorkingData;

		ARecastNavMesh* NavMesh = Data.NavMesh.Get();
		if (!NavMesh)
		{
			PCGLog::LogErrorOnGraph(LOCTEXT("NavMeshDestroyed", "The navmesh was destroyed during sampling."), Context);
			IterState.Phase = PCGNavigationMeshSampler::EPhase::Done;
			return;
		}

		const int32 EndTile = FMath::Min(Data.TileCursor + TilesPerSlice, Data.TileRefs.Num());
		for (; Data.TileCursor < EndTile; ++Data.TileCursor)
		{
			const FNavTileRef TileRef = Data.TileRefs[Data.TileCursor];
			const FBox TileBounds = NavMesh->GetNavMeshTileBounds(TileRef);

			// An invalid tile box tells us nothing, so fall back to gathering it rather than guessing.
			bool bTileForEdges = true;
			bool bTileForIslands = true;
			bool bTileInSampleBounds = true;
			if (TileBounds.IsValid)
			{
				if (!TileBounds.Intersect(Data.GatherBounds))
				{
					continue;
				}

				bTileForEdges = TileBounds.Intersect(Data.EdgeBounds);
				bTileForIslands = TileBounds.Intersect(Data.IslandBounds);
				bTileInSampleBounds = TileBounds.Intersect(Data.SampleBounds);
			}

			FRecastDebugGeometry DebugGeometry;
			DebugGeometry.bGatherNavMeshEdges = true;

			// NOTE: the return value is a "finished enumerating all tiles" flag, NOT success. On the
			// single-tile path it is always false, so testing it here would skip every tile.
			NavMesh->GetDebugGeometryForTile(DebugGeometry, TileRef);
			if (DebugGeometry.MeshVerts.Num() == 0)
			{
				continue;
			}

			++Data.TilesGathered;

			if (bTileForEdges)
			{
				for (int32 EdgeIndex = 0; EdgeIndex + 1 < DebugGeometry.NavMeshEdges.Num(); EdgeIndex += 2)
				{
					Data.BorderEdges.Add(FBorderEdge{ DebugGeometry.NavMeshEdges[EdgeIndex], DebugGeometry.NavMeshEdges[EdgeIndex + 1] });
				}
			}

			if (!bTileForIslands)
			{
				continue;
			}

			// Bucket 0 (RECAST_NULL_AREA) only holds polys that game code marked non-walkable at runtime; it is
			// skipped so no point lands on them and they never weld walkable regions together.
			static_assert(RECAST_NULL_AREA == 0, "Area bucket 0 is assumed to be the Recast null area.");
			for (int32 AreaId = RECAST_NULL_AREA + 1; AreaId < RECAST_MAX_AREAS; ++AreaId)
			{
				const TArray<int32>& Indices = DebugGeometry.AreaIndices[AreaId];
				for (int32 Index = 0; Index + 2 < Indices.Num(); Index += 3)
				{
					const int32 IA = Indices[Index];
					const int32 IB = Indices[Index + 1];
					const int32 IC = Indices[Index + 2];
					if (!DebugGeometry.MeshVerts.IsValidIndex(IA) || !DebugGeometry.MeshVerts.IsValidIndex(IB) || !DebugGeometry.MeshVerts.IsValidIndex(IC))
					{
						continue;
					}

					FNavTriangle& Triangle = Data.Triangles.Emplace_GetRef(FNavTriangle{ DebugGeometry.MeshVerts[IA], DebugGeometry.MeshVerts[IB], DebugGeometry.MeshVerts[IC], AreaId, bTileInSampleBounds });
					if (Triangle.bInSampleBounds)
					{
						FBox TriangleBounds(EForceInit::ForceInit);
						TriangleBounds += Triangle.A;
						TriangleBounds += Triangle.B;
						TriangleBounds += Triangle.C;
						Triangle.bInSampleBounds = TriangleBounds.Intersect(Data.SampleBounds);
					}
				}
			}
		}

		if (Data.TileCursor >= Data.TileRefs.Num())
		{
			IterState.Phase = ExecState.bComputeIslands ? PCGNavigationMeshSampler::EPhase::BuildIslands : PCGNavigationMeshSampler::EPhase::BuildEdgeGrid;
		}
	}

	void BuildIslandsChunk(IterStateType& IterState)
	{
		using namespace PCGNavigationMeshSampler;
		FWorkingData& Data = *IterState.WorkingData;
		const int32 NumTriangles = Data.Triangles.Num();

		if (!Data.bIslandStructuresInitialized)
		{
			Data.bIslandStructuresInitialized = true;
			Data.UnionFind.Init(NumTriangles);
			Data.TriangleIslandIds.SetNumUninitialized(NumTriangles);
			// Tiles carry their own vertex buffers, so positions must be welded or every tile becomes its own island.
			Data.WeldedVertices.Reserve(NumTriangles);
			Data.FirstTriangleByEdge.Reserve(NumTriangles * 2);
		}

		auto GetWeldedVertex = [&Data](const FVector& Position)
		{
			const FIntVector Key(FMath::RoundToInt(Position.X), FMath::RoundToInt(Position.Y), FMath::RoundToInt(Position.Z));
			if (const int32* Existing = Data.WeldedVertices.Find(Key))
			{
				return *Existing;
			}

			const int32 NewIndex = Data.WeldedVertices.Num();
			Data.WeldedVertices.Add(Key, NewIndex);
			return NewIndex;
		};

		if (Data.WeldCursor < NumTriangles)
		{
			const int32 End = FMath::Min(Data.WeldCursor + TrianglesPerSlice, NumTriangles);
			for (int32 TriangleIndex = Data.WeldCursor; TriangleIndex < End; ++TriangleIndex)
			{
				const FNavTriangle& Triangle = Data.Triangles[TriangleIndex];
				const int32 VertexIds[3] = { GetWeldedVertex(Triangle.A), GetWeldedVertex(Triangle.B), GetWeldedVertex(Triangle.C) };
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 First = VertexIds[Corner];
					const int32 Second = VertexIds[(Corner + 1) % 3];
					// Pack the vertex pair into a direction-independent 64-bit key.
					const uint64 EdgeKey = (static_cast<uint64>(FMath::Min(First, Second)) << 32) | static_cast<uint32>(FMath::Max(First, Second));

					if (const int32* FirstTriangle = Data.FirstTriangleByEdge.Find(EdgeKey))
					{
						Data.UnionFind.Union(TriangleIndex, *FirstTriangle);
					}
					else
					{
						Data.FirstTriangleByEdge.Add(EdgeKey, TriangleIndex);
					}
				}
			}

			Data.WeldCursor = End;
			return;
		}

		// Island ids are handed out in triangle order so a given navmesh + bounds reproduces them exactly.
		const int32 End = FMath::Min(Data.LabelCursor + TrianglesPerSlice, NumTriangles);
		for (int32 TriangleIndex = Data.LabelCursor; TriangleIndex < End; ++TriangleIndex)
		{
			const int32 Root = Data.UnionFind.Find(TriangleIndex);
			int32& IslandId = Data.IslandIdsByRoot.FindOrAdd(Root, INDEX_NONE);
			if (IslandId == INDEX_NONE)
			{
				IslandId = Data.IslandAreas.Add(0.0);
			}

			Data.TriangleIslandIds[TriangleIndex] = IslandId;

			// Margin triangles count toward the island area on purpose: it is a property of the island, not of the bounds.
			const FNavTriangle& Triangle = Data.Triangles[TriangleIndex];
			Data.IslandAreas[IslandId] += UE::Geometry::VectorUtil::Area(Triangle.A, Triangle.B, Triangle.C) / 10000.0;
		}

		Data.LabelCursor = End;

		if (Data.LabelCursor >= NumTriangles)
		{
			IterState.Phase = PCGNavigationMeshSampler::EPhase::BuildEdgeGrid;
		}
	}

	void BuildEdgeGridChunk(IterStateType& IterState)
	{
		using namespace PCGNavigationMeshSampler;
		FWorkingData& Data = *IterState.WorkingData;

		if (Data.EdgeCursor == 0)
		{
			Data.EdgeGrid.Initialize(MoveTemp(Data.BorderEdges), Data.EffectiveMaxSearchDistance);
		}

		const int32 EndEdge = FMath::Min(Data.EdgeCursor + EdgesPerSlice, Data.EdgeGrid.NumEdges());
		Data.EdgeGrid.AddEdgesToCells(Data.EdgeCursor, EndEdge - Data.EdgeCursor);
		Data.EdgeCursor = EndEdge;

		if (Data.EdgeCursor >= Data.EdgeGrid.NumEdges())
		{
			IterState.Phase = PCGNavigationMeshSampler::EPhase::CountSamples;
		}
	}

	void CountSamplesChunk(ContextType* Context, const ExecStateType& ExecState, IterStateType& IterState)
	{
		using namespace PCGNavigationMeshSampler;
		FWorkingData& Data = *IterState.WorkingData;
		const int32 NumTriangles = Data.Triangles.Num();

		if (Data.CountCursor == 0)
		{
			Data.SampleStartPerTriangle.SetNumUninitialized(NumTriangles + 1);
			Data.RunningSampleCount = 0;
		}

		const int32 End = FMath::Min(Data.CountCursor + TrianglesPerSlice, NumTriangles);
		for (int32 TriangleIndex = Data.CountCursor; TriangleIndex < End; ++TriangleIndex)
		{
			Data.SampleStartPerTriangle[TriangleIndex] = static_cast<int32>(Data.RunningSampleCount);

			const FNavTriangle& Triangle = Data.Triangles[TriangleIndex];
			if (!Triangle.bInSampleBounds)
			{
				continue;
			}

			const double AreaCm2 = UE::Geometry::VectorUtil::Area(Triangle.A, Triangle.B, Triangle.C);
			if (AreaCm2 <= UE_SMALL_NUMBER)
			{
				continue;
			}

			const double ExpectedSampleCount = ExecState.PointsPerSquareMeter * AreaCm2 / 10000.0;
			if (ExpectedSampleCount >= static_cast<double>(MAX_int32) || Data.RunningSampleCount + ExpectedSampleCount >= static_cast<double>(MAX_int32))
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("PointCountOverflow", "Skipped - tried to generate too many points ({0})."), Data.RunningSampleCount), Context);
				IterState.Phase = PCGNavigationMeshSampler::EPhase::Done;
				return;
			}

			// Stochastic rounding keeps density unbiased when a triangle is smaller than one point.
			int32 SampleCount = FMath::FloorToInt32(ExpectedSampleCount);
			FRandomStream RandomStream(PCGHelpers::ComputeSeed(ExecState.Seed, TriangleIndex));
			if (RandomStream.FRand() < ExpectedSampleCount - SampleCount)
			{
				++SampleCount;
			}

			Data.RunningSampleCount += SampleCount;
		}

		Data.CountCursor = End;

		if (Data.CountCursor >= NumTriangles)
		{
			Data.SampleStartPerTriangle[NumTriangles] = static_cast<int32>(Data.RunningSampleCount);
			Data.TotalSampleCount = static_cast<int32>(Data.RunningSampleCount);

			if (Data.TotalSampleCount == 0)
			{
				PCGE_LOG_C(Verbose, LogOnly, Context, LOCTEXT("NoPointsFromDensity", "Skipped - density yields no points"));
				IterState.Phase = PCGNavigationMeshSampler::EPhase::WriteAttributes;
				return;
			}

			if (PCGFeatureSwitches::CVarCheckSamplerMemory.GetValueOnAnyThread()
				&& PCGFeatureSwitches::Helpers::GetAvailableMemoryForSamplers() < (sizeof(FPCGPoint) * Data.TotalSampleCount))
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("TooManyPoints", "Skipped - tried to generate too many points ({0}).\nAdjust 'pcg.SamplerMemoryThreshold' if needed."), Data.TotalSampleCount), Context);
				IterState.Phase = PCGNavigationMeshSampler::EPhase::Done;
				return;
			}

			IterState.Phase = PCGNavigationMeshSampler::EPhase::SamplePoints;
		}
	}

	/** Returns false if the element is not done (async budget exhausted). */
	bool SamplePoints(ContextType* Context, const ExecStateType& ExecState, IterStateType& IterState)
	{
		using namespace PCGNavigationMeshSampler;
		FWorkingData* Data = IterState.WorkingData.Get();
		UPCGBasePointData* OutputData = IterState.OutputData;
		const ExecStateType* ExecStatePtr = &ExecState;

		auto InitializeFunc = [Data, OutputData, ExecStatePtr]()
		{
			OutputData->SetNumPoints(Data->TotalSampleCount, /*bInitializeValues=*/false);
			OutputData->AllocateProperties(EPCGPointNativeProperties::Transform | EPCGPointNativeProperties::Density | EPCGPointNativeProperties::Seed | EPCGPointNativeProperties::MetadataEntry);

			Data->AreaIds.SetNumUninitialized(Data->TotalSampleCount);
			Data->EdgeDistances.SetNumUninitialized(Data->TotalSampleCount);
			if (ExecStatePtr->bComputeEdgeDirection)
			{
				Data->EdgeDirections.SetNumUninitialized(Data->TotalSampleCount);
			}
			if (ExecStatePtr->bComputeIslands)
			{
				Data->IslandIds.SetNumUninitialized(Data->TotalSampleCount);
			}
		};

		auto ProcessRangeFunc = [Data, OutputData, ExecStatePtr](int32 StartReadIndex, int32 StartWriteIndex, int32 Count)
		{
			// Ranges are views; they are only valid once InitializeFunc has sized the data, and each chunk keeps its own.
			TPCGValueRange<FTransform> TransformRange = OutputData->GetTransformValueRange(/*bAllocate=*/false);
			TPCGValueRange<float> DensityRange = OutputData->GetDensityValueRange(/*bAllocate=*/false);
			TPCGValueRange<int32> SeedRange = OutputData->GetSeedValueRange(/*bAllocate=*/false);

			int32 NumWritten = 0;
			int32 TriangleIndex = Algo::UpperBound(Data->SampleStartPerTriangle, StartReadIndex) - 1;

			for (int32 ReadIndex = StartReadIndex; ReadIndex < StartReadIndex + Count; ++ReadIndex)
			{
				while (Data->SampleStartPerTriangle[TriangleIndex + 1] <= ReadIndex)
				{
					++TriangleIndex;
				}

				const FNavTriangle& Triangle = Data->Triangles[TriangleIndex];
				const int32 LocalSampleIndex = ReadIndex - Data->SampleStartPerTriangle[TriangleIndex];

				// Seeding from the triangle and sample indices keeps the output independent of chunking
				// and time-slice boundaries.
				FRandomStream RandomStream(PCGHelpers::ComputeSeed(ExecStatePtr->Seed, TriangleIndex, LocalSampleIndex));
				const double U = RandomStream.FRand();
				const double V = RandomStream.FRand();
				const FVector Position = UE::Geometry::VectorUtil::UniformSampleTrianglePoint(U, V, Triangle.A, Triangle.B, Triangle.C);
				if (!Data->SampleBounds.IsInsideOrOn(Position))
				{
					Data->RejectedByBounds.fetch_add(1, std::memory_order_relaxed);
					continue;
				}

				// The AABB test above is only a pre-filter; the bounding shape network decides for real,
				// so a spline or a rotated volume rejects by its actual shape, not its box.
				float Density = 1.0f;
				if (ExecStatePtr->BoundingShape)
				{
					FPCGPoint BoundingShapeSample;
					if (!ExecStatePtr->BoundingShape->SamplePoint(FTransform(Position), FBox(FVector::ZeroVector, FVector::ZeroVector), BoundingShapeSample, nullptr))
					{
						Data->RejectedByBounds.fetch_add(1, std::memory_order_relaxed);
						continue;
					}

					Density = BoundingShapeSample.Density;
				}

				// One lookup feeds both the erosion filter and the attributes, so they can never disagree.
				double EdgeDistance = Data->EffectiveMaxSearchDistance;
				FVector ClosestPoint = FVector::ZeroVector;
				const bool bFoundEdge = Data->EdgeGrid.FindNearest(Position, Data->EffectiveMaxSearchDistance, ExecStatePtr->VerticalEdgeTolerance, EdgeDistance, ClosestPoint);
				if (!bFoundEdge)
				{
					// No boundary in range: report the cap, never a sentinel.
					EdgeDistance = Data->EffectiveMaxSearchDistance;
					Data->CappedCount.fetch_add(1, std::memory_order_relaxed);
				}

				if (EdgeDistance < Data->ExtraRadius)
				{
					Data->RejectedByRadius.fetch_add(1, std::memory_order_relaxed);
					continue;
				}

				FRotator Rotation = FRotator::ZeroRotator;
				if (ExecStatePtr->bAlignToNavMesh)
				{
					FVector Normal = FVector::CrossProduct(Triangle.B - Triangle.A, Triangle.C - Triangle.A).GetSafeNormal();
					// The Recast->Unreal conversion mirrors the coordinate system, which flips triangle
					// winding, so the raw cross product of a walkable triangle points down.
					if (Normal.Z < 0.0)
					{
						Normal = -Normal;
					}
					Rotation = FRotationMatrix::MakeFromZ(Normal).Rotator();
				}

				const int32 WriteIndex = StartWriteIndex + NumWritten;
				TransformRange[WriteIndex] = FTransform(Rotation, Position);
				DensityRange[WriteIndex] = Density;
				SeedRange[WriteIndex] = PCGHelpers::ComputeSeedFromPosition(Position);

				Data->AreaIds[WriteIndex] = Triangle.AreaId;
				Data->EdgeDistances[WriteIndex] = EdgeDistance;
				if (ExecStatePtr->bComputeEdgeDirection)
				{
					Data->EdgeDirections[WriteIndex] = bFoundEdge ? (ClosestPoint - Position).GetSafeNormal2D() : FVector::ZeroVector;
				}
				if (ExecStatePtr->bComputeIslands)
				{
					Data->IslandIds[WriteIndex] = Data->TriangleIslandIds[TriangleIndex];
				}

				++NumWritten;
			}

			return NumWritten;
		};

		auto MoveDataRangeFunc = [Data, OutputData](int32 RangeStartIndex, int32 MoveToIndex, int32 NumElements)
		{
			OutputData->MoveRange(RangeStartIndex, MoveToIndex, NumElements);

			auto MoveValuesRange = [RangeStartIndex, MoveToIndex, NumElements](auto& Values)
			{
				if (!Values.IsEmpty() && NumElements > 0)
				{
					FMemory::Memmove(&Values[MoveToIndex], &Values[RangeStartIndex], NumElements * Values.GetTypeSize());
				}
			};
			MoveValuesRange(Data->AreaIds);
			MoveValuesRange(Data->EdgeDistances);
			MoveValuesRange(Data->EdgeDirections);
			MoveValuesRange(Data->IslandIds);
		};

		auto FinishedFunc = [Data, OutputData](int32 NumWritten)
		{
			OutputData->SetNumPoints(NumWritten);
			
			// For all the other arrays, the data will be copied and discarded, it is fine to not shrink them.
			Data->AreaIds.SetNum(NumWritten, EAllowShrinking::No);
			Data->EdgeDistances.SetNum(NumWritten, EAllowShrinking::No);
			if (!Data->EdgeDirections.IsEmpty())
			{
				Data->EdgeDirections.SetNum(NumWritten, EAllowShrinking::No);
			}
			if (!Data->IslandIds.IsEmpty())
			{
				Data->IslandIds.SetNum(NumWritten, EAllowShrinking::No);
			}
		};

		const bool bDone = FPCGAsync::AsyncProcessingRangeEx(
			&Context->AsyncState,
			Data->TotalSampleCount,
			InitializeFunc,
			ProcessRangeFunc,
			MoveDataRangeFunc,
			FinishedFunc,
			/*bEnableTimeSlicing=*/Context->TimeSliceIsEnabled());

		if (bDone)
		{
			IterState.Phase = PCGNavigationMeshSampler::EPhase::WriteAttributes;
		}

		return bDone;
	}

	// @todo_pcg: If performance/memory cost is too high, we could move this in the SamplePoints function.
	void WriteAttributes(ContextType* Context, const ExecStateType& ExecState, IterStateType& IterState)
	{
		using namespace PCGNavigationMeshSampler;
		FWorkingData& Data = *IterState.WorkingData;
		UPCGBasePointData* OutputData = IterState.OutputData;

		UPCGMetadata* Metadata = OutputData->MutableMetadata();
		check(Metadata);

		// Attributes are created even when no point survived, so downstream graphs see a stable schema.
		FPCGMetadataAttribute<int32>* AreaAttribute = Metadata->FindOrCreateAttribute<int32>(PCGNavigationMeshSamplerConstants::NavAreaAttributeName, 0, /*bAllowsInterpolation=*/false);
		FPCGMetadataAttribute<double>* EdgeDistanceAttribute = Metadata->FindOrCreateAttribute<double>(PCGNavigationMeshSamplerConstants::NavEdgeDistanceAttributeName, 0.0, /*bAllowsInterpolation=*/true);
		FPCGMetadataAttribute<int32>* IslandIdAttribute = ExecState.bComputeIslands
			? Metadata->FindOrCreateAttribute<int32>(PCGNavigationMeshSamplerConstants::NavIslandIdAttributeName, 0, /*bAllowsInterpolation=*/false)
			: nullptr;
		FPCGMetadataAttribute<double>* IslandAreaAttribute = ExecState.bComputeIslands
			? Metadata->FindOrCreateAttribute<double>(PCGNavigationMeshSamplerConstants::NavIslandAreaAttributeName, 0.0, /*bAllowsInterpolation=*/true)
			: nullptr;
		FPCGMetadataAttribute<FVector>* EdgeDirectionAttribute = ExecState.bComputeEdgeDirection
			? Metadata->FindOrCreateAttribute<FVector>(PCGNavigationMeshSamplerConstants::NavEdgeDirectionAttributeName, FVector::ZeroVector, /*bAllowsInterpolation=*/true)
			: nullptr;

		const int32 NumPoints = OutputData->GetNumPoints();
		if (NumPoints > 0)
		{
			TArray<int64> ParentKeys;
			ParentKeys.Init(PCGInvalidEntryKey, NumPoints);
			const TArray<int64> EntryKeys = Metadata->AddEntries(ParentKeys);

			TPCGValueRange<int64> MetadataEntryRange = OutputData->GetMetadataEntryValueRange(/*bAllocate=*/false);
			for (int32 Index = 0; Index < NumPoints; ++Index)
			{
				MetadataEntryRange[Index] = EntryKeys[Index];
			}

			AreaAttribute->SetValues(EntryKeys, Data.AreaIds);
			EdgeDistanceAttribute->SetValues(EntryKeys, Data.EdgeDistances);

			if (IslandIdAttribute && IslandAreaAttribute)
			{
				IslandIdAttribute->SetValues(EntryKeys, Data.IslandIds);

				TArray<double> IslandAreaValues;
				IslandAreaValues.SetNumUninitialized(NumPoints);
				for (int32 Index = 0; Index < NumPoints; ++Index)
				{
					IslandAreaValues[Index] = Data.IslandAreas[Data.IslandIds[Index]];
				}
				IslandAreaAttribute->SetValues(EntryKeys, IslandAreaValues);
			}

			if (EdgeDirectionAttribute)
			{
				EdgeDirectionAttribute->SetValues(EntryKeys, Data.EdgeDirections);
			}
		}

		IterState.Phase = PCGNavigationMeshSampler::EPhase::Done;
	}

	void LogGenerationStats(ContextType* Context, const IterStateType& IterState)
	{
		if (!IterState.WorkingData || !IterState.OutputData)
		{
			return;
		}

		const PCGNavigationMeshSampler::FWorkingData& Data = *IterState.WorkingData;
		PCGE_LOG_C(Verbose, LogOnly, Context, FText::Format(
			LOCTEXT("GenerationInfo", "Generated {0} points from {1} triangles across {2} tiles ({3} islands). Rejected {4} outside bounds, {5} within agent radius. Navmesh agent radius: {6} cm."),
			IterState.OutputData->GetNumPoints(), Data.Triangles.Num(), Data.TilesGathered, Data.IslandAreas.Num(),
			Data.RejectedByBounds.load(), Data.RejectedByRadius.load(), Data.NavMeshAgentRadius));
	}
#endif // WITH_RECAST
}

#if WITH_EDITOR
FText UPCGNavigationMeshSamplerSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip", "Samples points on the walkable polygons of the world's default Recast navmesh within the Bounding Shape (or the execution source bounds), and labels connected walkable islands.");
}

bool UPCGNavigationMeshSamplerSettings::IsPinUsedByNodeExecution(const UPCGPin* InPin) const
{
	return !bUnbounded || InPin->Properties.Label != PCGSurfaceSamplerConstants::BoundingShapeLabel;
}
#endif // WITH_EDITOR

TArray<FPCGPinProperties> UPCGNavigationMeshSamplerSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(PCGSurfaceSamplerConstants::BoundingShapeLabel, EPCGDataType::Spatial, /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true, LOCTEXT("BoundingShapePinTooltip",
		"Optional shape network that limits the sample generation domain. Points are only emitted where the navmesh lies inside this shape. "
		"If left unconnected, the bounds of the execution source (e.g. the PCG actor) are used instead."));
	return PinProperties;
}

TArray<FPCGPinProperties> UPCGNavigationMeshSamplerSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point);
	return PinProperties;
}

FPCGElementPtr UPCGNavigationMeshSamplerSettings::CreateElement() const
{
	return MakeShared<FPCGNavigationMeshSamplerElement>();
}

bool FPCGNavigationMeshSamplerElement::CanExecuteOnlyOnMainThread(FPCGContext* InContext) const
{
	// Navmesh tile access is only safe on the game thread. Once the geometry snapshot is taken (end of
	// the GatherTiles phase), every remaining phase is pure computation and can run on worker threads.
	if (!InContext || InContext->CurrentPhase == EPCGExecutionPhase::PrepareData)
	{
		return true;
	}

	const ContextType* Context = static_cast<const ContextType*>(InContext);
	const TArray<IterStateType>& IterStates = Context->GetPerIterationStateArray();
	return IterStates.IsEmpty() || IterStates[0].Phase == PCGNavigationMeshSampler::EPhase::GatherTiles;
}

bool FPCGNavigationMeshSamplerElement::PrepareDataInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGNavigationMeshSamplerElement::PrepareDataInternal);
	ContextType* Context = static_cast<ContextType*>(InContext);
	check(Context);

	const EPCGTimeSliceInitResult ExecInitResult = Context->InitializePerExecutionState(PCGNavigationMeshSamplerHelpers::InitializePerExecutionData);
	if (ExecInitResult == EPCGTimeSliceInitResult::AbortExecution)
	{
		return true;
	}

	const int32 NumIterations = (ExecInitResult == EPCGTimeSliceInitResult::Success) ? 1 : 0;
	Context->InitializePerIterationStates(NumIterations,
		[Context](IterStateType& OutState, const ExecStateType& ExecState, const uint32 IterationIndex)
		{
			return PCGNavigationMeshSamplerHelpers::InitializePerIterationData(Context, OutState, ExecState);
		});

	return true;
}

bool FPCGNavigationMeshSamplerElement::ExecuteInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGNavigationMeshSamplerElement::Execute);
	ContextType* TimeSlicedContext = static_cast<ContextType*>(InContext);
	check(TimeSlicedContext);

	if (!TimeSlicedContext->DataIsPreparedForExecution())
	{
		TimeSlicedContext->OutputData.TaggedData.Empty();
		return true;
	}

	// The execution would have resulted in an empty set of points; still emit an empty point data so
	// downstream nodes have a stable input.
	if (TimeSlicedContext->GetExecutionStateResult() == EPCGTimeSliceInitResult::NoOperation)
	{
		TimeSlicedContext->OutputData.TaggedData.Emplace_GetRef().Data = FPCGContext::NewPointData_AnyThread(InContext);
		return true;
	}

	return ExecuteSlice(TimeSlicedContext, [](ContextType* Context, const ExecStateType& ExecState, IterStateType& IterState, const uint32 IterationIndex)->bool
	{
		const EPCGTimeSliceInitResult InitResult = Context->GetIterationStateResult(IterationIndex);
		if (InitResult == EPCGTimeSliceInitResult::NoOperation)
		{
			Context->OutputData.TaggedData.Emplace_GetRef().Data = FPCGContext::NewPointData_AnyThread(Context);
			return true;
		}

		check(InitResult == EPCGTimeSliceInitResult::Success);

#if WITH_RECAST
		using namespace PCGNavigationMeshSamplerHelpers;

		while (true)
		{
			const PCGNavigationMeshSampler::EPhase PhaseAtStart = IterState.Phase;
			// Only SamplePoints can run out of async budget mid-chunk; every other phase always completes its chunk.
			bool bChunkDone = true;

			switch (IterState.Phase)
			{
			case PCGNavigationMeshSampler::EPhase::GatherTiles:
				GatherTilesChunk(Context, ExecState, IterState);
				break;
			case PCGNavigationMeshSampler::EPhase::BuildIslands:
				BuildIslandsChunk(IterState);
				break;
			case PCGNavigationMeshSampler::EPhase::BuildEdgeGrid:
				BuildEdgeGridChunk(IterState);
				break;
			case PCGNavigationMeshSampler::EPhase::CountSamples:
				CountSamplesChunk(Context, ExecState, IterState);
				break;
			case PCGNavigationMeshSampler::EPhase::SamplePoints:
				bChunkDone = SamplePoints(Context, ExecState, IterState);
				break;
			case PCGNavigationMeshSampler::EPhase::WriteAttributes:
				WriteAttributes(Context, ExecState, IterState);
				break;
			default:
				break;
			}

			if (IterState.Phase == PCGNavigationMeshSampler::EPhase::Done)
			{
				LogGenerationStats(Context, IterState);
				return true;
			}

			// Once the navmesh snapshot is complete, yield so the scheduler can migrate this task off
			// the game thread (CanExecuteOnlyOnMainThread flips to false).
			if (PhaseAtStart == PCGNavigationMeshSampler::EPhase::GatherTiles && IterState.Phase != PCGNavigationMeshSampler::EPhase::GatherTiles)
			{
				return false;
			}

			if (!bChunkDone || Context->ShouldStop())
			{
				return false;
			}
		}
#else
		// Unreachable: without Recast, PrepareData aborts before any iteration state exists.
		return true;
#endif // WITH_RECAST
	});
}

#undef LOCTEXT_NAMESPACE
