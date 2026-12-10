// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshElementLoopSelection.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "GroupTopology.h"
#include "Selection/GroupTopologySelector.h"
#include "Selections/GeometrySelection.h"
#include "Templates/Function.h"

using namespace UE::Geometry;

namespace DynamicMeshElementLoopSelectionLocals
{

[[nodiscard]] static int32 ResolveLoopElement(
	const FDynamicMesh3& InMesh, const FGroupTopology& InTopology, EGeometryElementType InElementType, uint64 InElement)
{
	const FGeoSelectionID SelectionID(InElement);
	switch (InElementType)
	{
	case EGeometryElementType::Vertex:
	{
		const int32 VertexID = static_cast<int32>(SelectionID.GeometryID);
		return InMesh.IsVertex(VertexID) && InTopology.GetCornerIDFromVertexID(VertexID) != IndexConstants::InvalidID ? VertexID : IndexConstants::InvalidID;
	}
	case EGeometryElementType::Edge:
	{
		const int32 GroupEdgeID = static_cast<int32>(SelectionID.TopologyID);
		return InTopology.Edges.IsValidIndex(GroupEdgeID) ? GroupEdgeID : IndexConstants::InvalidID;
	}
	case EGeometryElementType::Face:
	{
		const int32 GroupID = static_cast<int32>(SelectionID.TopologyID);
		return InTopology.FindGroupByID(GroupID) != nullptr ? GroupID : IndexConstants::InvalidID;
	}
	default:
		break;
	}
	return IndexConstants::InvalidID;
}

static void WalkEdgeLoop(
	const FGroupTopology& InTopology, int32 InStartEdgeID, int32 InFromCornerID, TFunctionRef<bool(int32 InEdgeID, bool bInForward)> InVisitEdge)
{
	FGroupTopologyUtils TopologyUtils;
	TopologyUtils.GroupTopology = &InTopology;

	const bool bBoundaryWalk = InTopology.IsBoundaryEdge(InStartEdgeID);
	TSet<int32> VisitedEdgeIDs;
	int32 EdgeID = InStartEdgeID;
	int32 CornerID = InFromCornerID;
	while (VisitedEdgeIDs.Contains(EdgeID) == false)
	{
		VisitedEdgeIDs.Add(EdgeID);
		const FIndex2i EndpointCorners = InTopology.Edges[EdgeID].EndpointCorners;
		const bool bForward = EndpointCorners.A == CornerID;
		if (InVisitEdge(EdgeID, bForward) == false)
		{
			return;
		}

		CornerID = bForward ? EndpointCorners.B : EndpointCorners.A;
		int32 NextEdgeID = IndexConstants::InvalidID;
		const bool bHasNextEdge = bBoundaryWalk
			? TopologyUtils.GetNextBoundaryLoopEdge(EdgeID, CornerID, NextEdgeID)
			: TopologyUtils.GetNextEdgeLoopEdge(EdgeID, CornerID, NextEdgeID);
		if (bHasNextEdge == false)
		{
			return;
		}
		EdgeID = NextEdgeID;
	}
}

static void WalkFaceLoop(
	const FGroupTopology& InTopology, int32 InStartGroupID, int32 InEnteredEdgeID, TFunctionRef<bool(int32 InGroupID)> InVisitGroup)
{
	FGroupTopologyUtils TopologyUtils;
	TopologyUtils.GroupTopology = &InTopology;

	TSet<int32> VisitedGroupIDs;
	int32 GroupID = InStartGroupID;
	int32 EdgeID = InEnteredEdgeID;
	while (GroupID != IndexConstants::InvalidID && VisitedGroupIDs.Contains(GroupID) == false)
	{
		VisitedGroupIDs.Add(GroupID);
		if (InVisitGroup(GroupID) == false)
		{
			return;
		}

		int32 OppositeEdgeID = IndexConstants::InvalidID;
		if (TopologyUtils.GetQuadOppositeEdge(EdgeID, GroupID, OppositeEdgeID) == false)
		{
			return;
		}
		EdgeID = OppositeEdgeID;
		GroupID = InTopology.Edges[EdgeID].OtherGroupID(GroupID);
	}
}

static void FindFullEdgeLoop(const FDynamicMesh3& InMesh, const FGroupTopology& InTopology, int32 InEdgeID, TArray<int32>& OutEdgeIDs)
{
	FGroupTopologySelection LoopSelection;
	LoopSelection.SelectedEdgeIDs.Add(InEdgeID);
	FGroupTopologySelector LoopSelector(&InMesh, &InTopology);
	LoopSelector.ExpandSelectionByEdgeLoops(LoopSelection);
	LoopSelector.ExpandSelectionByBoundaryLoops(LoopSelection);
	OutEdgeIDs = LoopSelection.SelectedEdgeIDs.Array();
}

[[nodiscard]] static int32 FindNeighborGroupEdge(const FGroupTopology& InTopology, int32 InFromVertexID, int32 InToVertexID)
{
	const int32 FromCornerID = InTopology.GetCornerIDFromVertexID(InFromVertexID);
	const int32 ToCornerID = InTopology.GetCornerIDFromVertexID(InToVertexID);

	TArray<int32> CornerEdgeIDs;
	InTopology.FindCornerNbrEdges(FromCornerID, CornerEdgeIDs);
	for (const int32 EdgeID : CornerEdgeIDs)
	{
		const FIndex2i EndpointCorners = InTopology.Edges[EdgeID].EndpointCorners;
		if (EndpointCorners.A == ToCornerID || EndpointCorners.B == ToCornerID)
		{
			return EdgeID;
		}
	}
	return IndexConstants::InvalidID;
}

[[nodiscard]] static bool FindVertexLoop(
	const FDynamicMesh3& InMesh, const FGroupTopology& InTopology, int32 InFromVertexID, int32 InToVertexID, TArray<int32>& OutVertexIDs)
{
	const int32 NeighborEdgeID = FindNeighborGroupEdge(InTopology, InFromVertexID, InToVertexID);
	if (NeighborEdgeID != IndexConstants::InvalidID)
	{
		TArray<int32> LoopEdgeIDs;
		FindFullEdgeLoop(InMesh, InTopology, NeighborEdgeID, LoopEdgeIDs);
		for (const int32 LoopEdgeID : LoopEdgeIDs)
		{
			OutVertexIDs.Append(InTopology.GetGroupEdgeVertices(LoopEdgeID));
		}
		return true;
	}

	const int32 FromCornerID = InTopology.GetCornerIDFromVertexID(InFromVertexID);
	TArray<int32> StartEdgeIDs;
	InTopology.FindCornerNbrEdges(FromCornerID, StartEdgeIDs);

	bool bFound = false;
	TArray<int32> WalkVertexIDs;
	for (const int32 StartEdgeID : StartEdgeIDs)
	{
		WalkVertexIDs.Reset();
		WalkVertexIDs.Add(InFromVertexID);
		bool bReached = false;
		WalkEdgeLoop(InTopology, StartEdgeID, FromCornerID, [&InTopology, InToVertexID, &WalkVertexIDs, &bReached](int32 InEdgeID, bool bInForward)
		{
			const TArray<int32>& SpanVertexIDs = InTopology.GetGroupEdgeVertices(InEdgeID);
			const int32 NumSpanVertices = SpanVertexIDs.Num();
			for (int32 SpanIndex = 1; SpanIndex < NumSpanVertices; ++SpanIndex)
			{
				const int32 VertexID = SpanVertexIDs[bInForward ? SpanIndex : NumSpanVertices - 1 - SpanIndex];
				WalkVertexIDs.Add(VertexID);
				if (VertexID == InToVertexID)
				{
					bReached = true;
					return false;
				}
			}
			return true;
		});

		if (bReached && (bFound == false || WalkVertexIDs.Num() < OutVertexIDs.Num()))
		{
			OutVertexIDs = WalkVertexIDs;
			bFound = true;
		}
	}
	return bFound;
}

/** Find the shortest run of edges from InFromEdgeID to InToEdgeID, or the whole loop if they are neighbors on it */
[[nodiscard]] static bool FindEdgeLoop(
	const FDynamicMesh3& InMesh, const FGroupTopology& InTopology, int32 InFromEdgeID, int32 InToEdgeID, TArray<int32>& OutEdgeIDs)
{
	const FIndex2i EndpointCorners = InTopology.Edges[InFromEdgeID].EndpointCorners;
	bool bFound = false;
	TArray<int32> WalkEdgeIDs;
	for (const int32 FromCornerID : { EndpointCorners.A, EndpointCorners.B })
	{
		if (FromCornerID == IndexConstants::InvalidID)
		{
			continue;
		}

		WalkEdgeIDs.Reset();
		bool bReached = false;
		WalkEdgeLoop(InTopology, InFromEdgeID, FromCornerID, [InToEdgeID, &WalkEdgeIDs, &bReached](int32 InEdgeID, bool bInForward)
		{
			WalkEdgeIDs.Add(InEdgeID);
			bReached = InEdgeID == InToEdgeID;
			return bReached == false;
		});

		if (bReached && (bFound == false || WalkEdgeIDs.Num() < OutEdgeIDs.Num()))
		{
			OutEdgeIDs = WalkEdgeIDs;
			bFound = true;
		}
	}

	if (bFound && OutEdgeIDs.Num() == 2)
	{
		OutEdgeIDs.Reset();
		FindFullEdgeLoop(InMesh, InTopology, InToEdgeID, OutEdgeIDs);
	}
	return bFound;
}

[[nodiscard]] static bool FindFaceLoop(const FGroupTopology& InTopology, int32 InFromGroupID, int32 InToGroupID, TArray<int32>& OutGroupIDs)
{
	const FGroupTopology::FGroup* FromGroup = InTopology.FindGroupByID(InFromGroupID);
	for (const FGroupTopology::FGroupBoundary& Boundary : FromGroup->Boundaries)
	{
		for (const int32 EdgeID : Boundary.GroupEdges)
		{
			if (InTopology.Edges[EdgeID].OtherGroupID(InFromGroupID) == InToGroupID)
			{
				TSet<int32> LoopGroupIDs;
				const auto AddGroup = [&LoopGroupIDs](int32 InGroupID)
				{
					LoopGroupIDs.Add(InGroupID);
					return true;
				};
				WalkFaceLoop(InTopology, InFromGroupID, EdgeID, AddGroup);
				WalkFaceLoop(InTopology, InToGroupID, EdgeID, AddGroup);
				OutGroupIDs = LoopGroupIDs.Array();
				return true;
			}
		}
	}

	bool bFound = false;
	TArray<int32> WalkGroupIDs;
	for (const FGroupTopology::FGroupBoundary& Boundary : FromGroup->Boundaries)
	{
		for (const int32 EdgeID : Boundary.GroupEdges)
		{
			const int32 NextGroupID = InTopology.Edges[EdgeID].OtherGroupID(InFromGroupID);
			if (NextGroupID == IndexConstants::InvalidID)
			{
				continue;
			}

			WalkGroupIDs.Reset();
			WalkGroupIDs.Add(InFromGroupID);
			bool bReached = false;
			WalkFaceLoop(InTopology, NextGroupID, EdgeID, [InToGroupID, &WalkGroupIDs, &bReached](int32 InGroupID)
			{
				WalkGroupIDs.Add(InGroupID);
				bReached = InGroupID == InToGroupID;
				return bReached == false;
			});

			if (bReached && (bFound == false || WalkGroupIDs.Num() < OutGroupIDs.Num()))
			{
				OutGroupIDs = WalkGroupIDs;
				bFound = true;
			}
		}
	}
	return bFound;
}

/** Polygroup edges and faces are identified by their topology ID alone, paired with any of their mesh elements */
[[nodiscard]] static TSet<uint32> GetSelectedTopologyIDs(const FGeometrySelection& InSelection)
{
	TSet<uint32> TopologyIDs;
	TopologyIDs.Reserve(InSelection.Num());
	for (const uint64 SelectedElement : InSelection.Selection)
	{
		TopologyIDs.Add(FGeoSelectionID(SelectedElement).TopologyID);
	}
	return TopologyIDs;
}

static void AddLoopVertices(const FGroupTopology& InTopology, const TArray<int32>& InVertexIDs, FGeometrySelection& InOutSelection)
{
	for (const int32 VertexID : InVertexIDs)
	{
		const int32 CornerID = InTopology.GetCornerIDFromVertexID(VertexID);
		if (CornerID != IndexConstants::InvalidID)
		{
			InOutSelection.Selection.Add(FGeoSelectionID(static_cast<uint32>(VertexID), static_cast<uint32>(CornerID)).Encoded());
		}
	}
}

static void AddLoopEdges(const FDynamicMesh3& InMesh, const FGroupTopology& InTopology, const TArray<int32>& InGroupEdgeIDs, FGeometrySelection& InOutSelection)
{
	const TSet<uint32> SelectedGroupEdgeIDs = GetSelectedTopologyIDs(InOutSelection);
	for (const int32 GroupEdgeID : InGroupEdgeIDs)
	{
		if (SelectedGroupEdgeIDs.Contains(static_cast<uint32>(GroupEdgeID)) == false)
		{
			const FMeshTriEdgeID FirstTriEdgeID = InMesh.GetTriEdgeIDFromEdgeID(InTopology.GetGroupEdgeEdges(GroupEdgeID)[0]);
			InOutSelection.Selection.Add(FGeoSelectionID(FirstTriEdgeID.Encoded(), static_cast<uint32>(GroupEdgeID)).Encoded());
		}
	}
}

static void AddLoopFaces(const FGroupTopology& InTopology, const TArray<int32>& InGroupIDs, FGeometrySelection& InOutSelection)
{
	const TSet<uint32> SelectedGroupIDs = GetSelectedTopologyIDs(InOutSelection);
	for (const int32 GroupID : InGroupIDs)
	{
		const FGroupTopology::FGroup* Group = InTopology.FindGroupByID(GroupID);
		if (Group != nullptr && Group->Triangles.IsEmpty() == false && SelectedGroupIDs.Contains(static_cast<uint32>(GroupID)) == false)
		{
			InOutSelection.Selection.Add(FGeoSelectionID::GroupFace(Group->Triangles[0], GroupID).Encoded());
		}
	}
}

} // namespace DynamicMeshElementLoopSelectionLocals

bool UE::Geometry::AddElementLoopToSelection(
	const FDynamicMesh3& InMesh,
	const FGroupTopology& InTopology,
	uint64 InAnchorElement,
	uint64 InClickedElement,
	FGeometrySelection& InOutSelection)
{
	using namespace DynamicMeshElementLoopSelectionLocals;

	if (InOutSelection.TopologyType != EGeometryTopologyType::Polygroup)
	{
		return false;
	}

	// The same element twice gives no direction to walk in
	const int32 AnchorLoopElement = ResolveLoopElement(InMesh, InTopology, InOutSelection.ElementType, InAnchorElement);
	const int32 ClickedLoopElement = ResolveLoopElement(InMesh, InTopology, InOutSelection.ElementType, InClickedElement);
	if (AnchorLoopElement == IndexConstants::InvalidID || ClickedLoopElement == IndexConstants::InvalidID || AnchorLoopElement == ClickedLoopElement)
	{
		return false;
	}

	switch (InOutSelection.ElementType)
	{
	case EGeometryElementType::Vertex:
	{
		TArray<int32> LoopVertexIDs;
		if (FindVertexLoop(InMesh, InTopology, AnchorLoopElement, ClickedLoopElement, LoopVertexIDs) == false)
		{
			return false;
		}
		AddLoopVertices(InTopology, LoopVertexIDs, InOutSelection);
		return true;
	}
	case EGeometryElementType::Edge:
	{
		TArray<int32> LoopEdgeIDs;
		if (FindEdgeLoop(InMesh, InTopology, AnchorLoopElement, ClickedLoopElement, LoopEdgeIDs) == false)
		{
			return false;
		}
		AddLoopEdges(InMesh, InTopology, LoopEdgeIDs, InOutSelection);
		return true;
	}
	case EGeometryElementType::Face:
	{
		TArray<int32> LoopGroupIDs;
		if (FindFaceLoop(InTopology, AnchorLoopElement, ClickedLoopElement, LoopGroupIDs) == false)
		{
			return false;
		}
		AddLoopFaces(InTopology, LoopGroupIDs, InOutSelection);
		return true;
	}
	default:
		break;
	}
	return false;
}
