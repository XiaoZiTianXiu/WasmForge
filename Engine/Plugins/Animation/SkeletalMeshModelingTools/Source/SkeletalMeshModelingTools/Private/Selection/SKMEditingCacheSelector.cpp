// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/SKMEditingCacheSelector.h"

#include "SkeletalMeshEditingCache.h"
#include "SkeletalMeshModelingToolsEditorMode.h"
#include "Components/SKMBackedDynaMeshComponent.h"
#include "DynamicSubmesh3.h"
#include "GroupTopology.h"
#include "Operations/GroupTopologyDeformer.h"
#include "Selection/DynamicMeshElementLoopSelection.h"
#include "Selection/GeometrySelectionVisualizer.h"
#include "Selections/GeometrySelectionUtil.h"

using namespace UE::Geometry;


// ============================================================================
// Selection remapping helper (editing-mesh IDs -> preview-mesh IDs)
// ============================================================================

namespace SkeletalMeshEditingCacheSelector::Private
{

enum class ERemapSelectionMode : uint8
{
	// Remap both the hard selection and the soft-selected vertices.
	IncludeSoftSelection,
	// Remap only the hard selection; leave SoftSelectedVertices empty.
	SelectionOnly
};

FGeometrySelection RemapSelectionToPreviewMesh(
	const FGeometrySelection& EditingSelection,
	const FDynamicSubmesh3* SubmeshMapping,
	const FGroupTopology* PreviewGroupTopology = nullptr,
	ERemapSelectionMode RemapMode = ERemapSelectionMode::IncludeSoftSelection)
{
	if (!SubmeshMapping)
	{
		return EditingSelection;
	}

	FGeometrySelection PreviewSelection;
	PreviewSelection.ElementType = EditingSelection.ElementType;
	PreviewSelection.TopologyType = EditingSelection.TopologyType;
	PreviewSelection.Selection.Reserve(EditingSelection.Selection.Num());

	for (uint64 EncodedID : EditingSelection.Selection)
	{
		FGeoSelectionID SelID(EncodedID);
		FGeoSelectionID PreviewSelID;
		bool bValid = false;

		if (EditingSelection.TopologyType == EGeometryTopologyType::Triangle)
		{
			switch (EditingSelection.ElementType)
			{
			case EGeometryElementType::Face:
			{
				int32 PreviewTID = SubmeshMapping->MapTriangleToSubmesh(static_cast<int32>(SelID.GeometryID));
				if (PreviewTID != FDynamicMesh3::InvalidID) { PreviewSelID = FGeoSelectionID::MeshTriangle(PreviewTID); bValid = true; }
				break;
			}
			case EGeometryElementType::Edge:
			{
				FMeshTriEdgeID TriEdge(SelID.GeometryID);
				int32 PreviewTID = SubmeshMapping->MapTriangleToSubmesh(static_cast<int32>(TriEdge.TriangleID));
				if (PreviewTID != FDynamicMesh3::InvalidID) { PreviewSelID = FGeoSelectionID::MeshEdge(FMeshTriEdgeID(PreviewTID, TriEdge.TriEdgeIndex)); bValid = true; }
				break;
			}
			case EGeometryElementType::Vertex:
			{
				int32 PreviewVID = SubmeshMapping->MapVertexToSubmesh(static_cast<int32>(SelID.GeometryID));
				if (PreviewVID != FDynamicMesh3::InvalidID) { PreviewSelID = FGeoSelectionID::MeshVertex(PreviewVID); bValid = true; }
				break;
			}
			}
		}
		else if (EditingSelection.TopologyType == EGeometryTopologyType::Polygroup)
		{
			switch (EditingSelection.ElementType)
			{
			case EGeometryElementType::Face:
			{
				int32 PreviewTID = SubmeshMapping->MapTriangleToSubmesh(static_cast<int32>(SelID.GeometryID));
				int32 PreviewGID = SubmeshMapping->MapGroupToSubmesh(static_cast<int32>(SelID.TopologyID));
				if (PreviewTID != FDynamicMesh3::InvalidID && PreviewGID != FDynamicMesh3::InvalidID)
				{
					PreviewSelID = FGeoSelectionID::GroupFace(PreviewTID, PreviewGID);
					bValid = true;
				}
				break;
			}
			case EGeometryElementType::Edge:
			{
				if (PreviewGroupTopology)
				{
					FMeshTriEdgeID EditingTriEdge(SelID.GeometryID);
					const FDynamicMesh3* BaseMesh = SubmeshMapping->GetBaseMesh();
					int32 EditingEdgeID = BaseMesh->GetTriEdge(EditingTriEdge.TriangleID, EditingTriEdge.TriEdgeIndex);
					int32 PreviewEdgeID = SubmeshMapping->MapEdgeToSubmesh(EditingEdgeID);
					if (PreviewEdgeID != FDynamicMesh3::InvalidID)
					{
						int32 PreviewGroupEdgeID = PreviewGroupTopology->FindGroupEdgeID(PreviewEdgeID);
						FMeshTriEdgeID PreviewTriEdge = SubmeshMapping->GetSubmesh().GetTriEdgeIDFromEdgeID(PreviewEdgeID);
						if (PreviewGroupEdgeID >= 0 && PreviewTriEdge.TriangleID != FDynamicMesh3::InvalidID)
						{
							PreviewSelID = FGeoSelectionID(PreviewTriEdge.Encoded(), PreviewGroupEdgeID);
							bValid = true;
						}
					}
				}
				break;
			}
			case EGeometryElementType::Vertex:
			{
				int32 PreviewVID = SubmeshMapping->MapVertexToSubmesh(static_cast<int32>(SelID.GeometryID));
				if (PreviewVID != FDynamicMesh3::InvalidID && PreviewGroupTopology)
				{
					// Corner IDs differ between topologies, and consumers such as FGroupTopologyDeformer and
					// MakeSelectAllConnectedSelection read TopologyID as the corner, so it must be re-derived here.
					const int32 PreviewCornerID = PreviewGroupTopology->GetCornerIDFromVertexID(PreviewVID);
					if (PreviewCornerID != IndexConstants::InvalidID)
					{
						PreviewSelID = FGeoSelectionID(static_cast<uint32>(PreviewVID), static_cast<uint32>(PreviewCornerID));
						bValid = true;
					}
				}
				break;
			}
			}
		}

		if (bValid)
		{
			PreviewSelection.Selection.Add(PreviewSelID.Encoded());
		}
	}

	if (RemapMode == ERemapSelectionMode::IncludeSoftSelection)
	{
		PreviewSelection.SoftSelectedVertices.Reserve(EditingSelection.SoftSelectedVertices.Num());
		for (const TPair<uint64, double>& Pair : EditingSelection.SoftSelectedVertices)
		{
			const int32 EditingVID = static_cast<int32>(FGeoSelectionID(Pair.Key).GeometryID);
			const int32 PreviewVID = SubmeshMapping->MapVertexToSubmesh(EditingVID);
			if (PreviewVID != FDynamicMesh3::InvalidID)
			{
				FGeoSelectionID PreviewSoftSelID = FGeoSelectionID::MeshVertex(PreviewVID);
				if (EditingSelection.TopologyType == EGeometryTopologyType::Polygroup)
				{
					// FGroupTopologyDeformer also reads soft-selected vertices' TopologyID as their corner. A non-corner
					// gets InvalidID, which the deformer's range check rejects while the vertex keeps its weight.
					const int32 PreviewCornerID = PreviewGroupTopology ? PreviewGroupTopology->GetCornerIDFromVertexID(PreviewVID) : IndexConstants::InvalidID;
					PreviewSoftSelID = FGeoSelectionID(static_cast<uint32>(PreviewVID), static_cast<uint32>(PreviewCornerID));
				}
				PreviewSelection.SoftSelectedVertices.Add(PreviewSoftSelID.Encoded(), Pair.Value);
			}
		}
	}

	return PreviewSelection;
}


/**
 * Remap a single encoded selection element ID from preview-mesh space to editing-mesh space.
 * Returns the input unchanged when no conversion applies (e.g. polygroup-edge mapping fails).
 */
static FGeoSelectionID RemapPreviewIDToEditingMesh(
	FGeoSelectionID PreviewID,
	EGeometryTopologyType TopologyType,
	EGeometryElementType ElementType,
	const FDynamicSubmesh3* SubmeshMapping,
	UDynamicMesh* PreviewMesh,
	UDynamicMesh* InEditingMesh,
	const FGroupTopology* EditingTopology)
{
	if (TopologyType == EGeometryTopologyType::Triangle)
	{
		if (ElementType == EGeometryElementType::Face)
		{
			int32 EditingTID = SubmeshMapping->MapTriangleToBaseMesh(static_cast<int32>(PreviewID.GeometryID));
			return FGeoSelectionID::MeshTriangle(EditingTID);
		}
		else if (ElementType == EGeometryElementType::Edge)
		{
			FMeshTriEdgeID PreviewTriEdge(PreviewID.GeometryID);
			int32 EditingTID = SubmeshMapping->MapTriangleToBaseMesh(static_cast<int32>(PreviewTriEdge.TriangleID));
			return FGeoSelectionID::MeshEdge(FMeshTriEdgeID(EditingTID, PreviewTriEdge.TriEdgeIndex));
		}
		else if (ElementType == EGeometryElementType::Vertex)
		{
			int32 EditingVID = SubmeshMapping->MapVertexToBaseMesh(static_cast<int32>(PreviewID.GeometryID));
			return FGeoSelectionID::MeshVertex(EditingVID);
		}
	}
	else if (TopologyType == EGeometryTopologyType::Polygroup)
	{
		if (ElementType == EGeometryElementType::Face)
		{
			int32 EditingTID = SubmeshMapping->MapTriangleToBaseMesh(static_cast<int32>(PreviewID.GeometryID));
			int32 EditingGroupID = SubmeshMapping->MapGroupToBaseMesh(static_cast<int32>(PreviewID.TopologyID));
			return FGeoSelectionID(static_cast<uint32>(EditingTID), static_cast<uint32>(EditingGroupID));
		}
		else if (ElementType == EGeometryElementType::Edge)
		{
			FMeshTriEdgeID PreviewTriEdge(PreviewID.GeometryID);
			int32 PreviewEdgeID = -1;
			PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh)
			{
				PreviewEdgeID = Mesh.IsTriangle(PreviewTriEdge.TriangleID) ?
					Mesh.GetTriEdge(PreviewTriEdge.TriangleID, PreviewTriEdge.TriEdgeIndex) : IndexConstants::InvalidID;
			});
			int32 EditingEID = SubmeshMapping->MapEdgeToBaseMesh(PreviewEdgeID);
			if (EditingEID != FDynamicMesh3::InvalidID && EditingTopology)
			{
				int32 EditingGroupEdgeID = EditingTopology->FindGroupEdgeID(EditingEID);
				FMeshTriEdgeID EditingTriEdgeID;
				InEditingMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) { EditingTriEdgeID = Mesh.GetTriEdgeIDFromEdgeID(EditingEID); });
				return FGeoSelectionID(EditingTriEdgeID.Encoded(), static_cast<uint32>(EditingGroupEdgeID));
			}
		}
		else if (ElementType == EGeometryElementType::Vertex)
		{
			int32 EditingVID = SubmeshMapping->MapVertexToBaseMesh(static_cast<int32>(PreviewID.GeometryID));
			int32 EditingCornerID = EditingTopology ? EditingTopology->GetCornerIDFromVertexID(EditingVID) : 0;
			return FGeoSelectionID(static_cast<uint32>(EditingVID), static_cast<uint32>(EditingCornerID));
		}
	}
	return PreviewID;
}


/**
 * Remap encoded selection element IDs from preview-mesh space to editing-mesh space.
 * Handles all topology/element type combinations.
 */
static void RemapPreviewIDsToEditingMesh(
	TArray<uint64>& Elements,
	EGeometryTopologyType TopologyType,
	EGeometryElementType ElementType,
	const FDynamicSubmesh3* SubmeshMapping,
	UDynamicMesh* PreviewMesh,
	UDynamicMesh* InEditingMesh,
	const FGroupTopology* EditingTopology)
{
	for (uint64& Encoded : Elements)
	{
		Encoded = RemapPreviewIDToEditingMesh(FGeoSelectionID(Encoded), TopologyType, ElementType,
			SubmeshMapping, PreviewMesh, InEditingMesh, EditingTopology).Encoded();
	}
}


static TArray<int32> MapPreviewVerticesToEditingMesh(
	const TSet<int32>& PreviewVertices,
	const FDynamicSubmesh3* SubmeshMapping)
{
	TArray<int32> EditingVertices;
	EditingVertices.Reserve(PreviewVertices.Num());
	for (int32 PreviewVertexID : PreviewVertices)
	{
		const int32 EditingVertexID = SubmeshMapping ? SubmeshMapping->MapVertexToBaseMesh(PreviewVertexID) : PreviewVertexID;
		if (EditingVertexID != FDynamicMesh3::InvalidID)
		{
			EditingVertices.Add(EditingVertexID);
		}
	}
	return EditingVertices;
}

static void AppendOtherTriEdgeIDs(const FDynamicMesh3& InMesh, uint64 InTriEdgeElement, TArray<uint64>& InOutElements)
{
	const FMeshTriEdgeID TriEdgeID(FGeoSelectionID(InTriEdgeElement).GeometryID);
	const int32 EdgeID = InMesh.IsTriangle(TriEdgeID.TriangleID) ? InMesh.GetTriEdge(TriEdgeID.TriangleID, TriEdgeID.TriEdgeIndex) : IndexConstants::InvalidID;
	if (InMesh.IsEdge(EdgeID) == false)
	{
		return;
	}

	InMesh.EnumerateTriEdgeIDsFromEdgeID(EdgeID, [&TriEdgeID, &InOutElements](const FMeshTriEdgeID InOtherTriEdgeID)
	{
		if (InOtherTriEdgeID.TriangleID != TriEdgeID.TriangleID)
		{
			InOutElements.Add(InOtherTriEdgeID.Encoded());
		}
	});
}

} // namespace SkeletalMeshEditingCacheSelector::Private

using namespace SkeletalMeshEditingCacheSelector::Private;


// ============================================================================
// Custom Transformers (remap selection in BeginTransform, then delegate to base)
// ============================================================================

void FSkeletalMeshEditingCacheSelectionTransformer::BeginTransform(const FGeometrySelection& Selection)
{
	FGeometrySelection PreviewSelection = RemapSelectionToPreviewMesh(Selection, IsolationSubmeshMapping, PreviewGroupTopology);
	FBasicDynamicMeshSelectionTransformer::BeginTransform(PreviewSelection);
}

void FSkeletalMeshEditingCachePolygroupTransformer::BeginTransform(const FGeometrySelection& Selection)
{
	FGeometrySelection PreviewSelection = RemapSelectionToPreviewMesh(Selection, IsolationSubmeshMapping, PreviewGroupTopology);
	FDynamicMeshPolygroupTransformer::BeginTransform(PreviewSelection);
}

TArray<int32> FSkeletalMeshEditingCacheSelectionTransformer::GetTransformedEditingMeshVertices() const
{
	TSet<int32> PreviewVertices(MeshVertices);
	return MapPreviewVerticesToEditingMesh(PreviewVertices, IsolationSubmeshMapping);
}

TArray<int32> FSkeletalMeshEditingCachePolygroupTransformer::GetTransformedEditingMeshVertices() const
{
	TSet<int32> PreviewVertices(MeshVertices);
	if (!bFallbackToSimpleTransform && LinearDeformer.IsValid())
	{
		PreviewVertices.Append(LinearDeformer->GetModifiedVertices());
	}
	return MapPreviewVerticesToEditingMesh(PreviewVertices, IsolationSubmeshMapping);
}


// ============================================================================
// Lifecycle
// ============================================================================

FSkeletalMeshEditingCacheSelector::~FSkeletalMeshEditingCacheSelector() = default;

void FSkeletalMeshEditingCacheSelector::InitializeFromEditingCache(
	FGeometryIdentifier InSourceGeometryIdentifier,
	USkeletalMeshEditingCache* InEditingCache,
	TFunction<FName()> InGetEditingMorphTargetFunc)
{
	check(InEditingCache);

	WeakEditingCache = InEditingCache;
	GetEditingMorphTargetFunc = MoveTemp(InGetEditingMorphTargetFunc);

	// Store editing mesh reference (for topology/selection ID queries)
	USkeletalMeshBackedDynamicMeshComponent* EditingMeshComponent = InEditingCache->GetEditingMeshComponent();
	EditingMesh = EditingMeshComponent->GetDynamicMesh();
	EditingMeshIdentifier = FGeometryIdentifier::PrimitiveComponent(EditingMeshComponent, FGeometryIdentifier::EObjectType::DynamicMeshComponent);

	// Listen for editing mesh changes to invalidate editing topology cache
	EditingMesh_OnMeshChangedHandle = EditingMesh->OnMeshChanged().AddLambda(
		[this](UDynamicMesh*, FDynamicMeshChangeInfo)
		{
			// Our own transform commits only move vertices, so the group topology is still valid and
			// rebuilding it would hitch the next isolated hover.
			if (!bCommittingVertexOnlyEdit)
			{
				InvalidateEditingMeshCaches();
			}
		});

	// Base class: TargetMesh = PREVIEW mesh (for spatial queries, transformers, rendering)
	UDynamicMeshComponent* PreviewComponent = CastChecked<UDynamicMeshComponent>(InEditingCache->GetPreviewMeshComponent());
	TWeakObjectPtr<USkeletalMeshEditingCache> WeakCache = InEditingCache;
	Initialize(InSourceGeometryIdentifier, PreviewComponent->GetDynamicMesh(),
		[WeakCache]() -> FTransformSRT3d
		{
			return WeakCache.IsValid() ? FTransformSRT3d(WeakCache->GetTransform()) : FTransformSRT3d::Identity();
		});
	BindPreviewMeshChangedHandler();

	// Subscribe to isolation changes
	OnIsolationChangedHandle = InEditingCache->GetOnIsolationChanged().AddRaw(this, &FSkeletalMeshEditingCacheSelector::HandleIsolationChanged);

	// Set initial isolation state
	if (InEditingCache->HasIsolation())
	{
		SetActiveSubmeshMapping(InEditingCache->GetIsolationSubmesh());
		RebuildPreviewGroupTopologyIfNeeded();
	}
}

void FSkeletalMeshEditingCacheSelector::Shutdown()
{
	if (USkeletalMeshEditingCache* Cache = WeakEditingCache.Get())
	{
		Cache->GetOnIsolationChanged().Remove(OnIsolationChangedHandle);
		OnIsolationChangedHandle.Reset();
	}

	if (EditingMesh.IsValid() && EditingMesh_OnMeshChangedHandle.IsValid())
	{
		EditingMesh->OnMeshChanged().Remove(EditingMesh_OnMeshChangedHandle);
		EditingMesh_OnMeshChangedHandle.Reset();
	}

	EditingGroupTopology.Reset();
	EditingMesh = nullptr;
	ActiveSubmeshMapping = nullptr;

	FBaseDynamicMeshSelector::Shutdown();
}

bool FSkeletalMeshEditingCacheSelector::Restore()
{
	if (!FBaseDynamicMeshSelector::Restore())
	{
		return false;
	}

	BindPreviewMeshChangedHandler();
	RebuildPreviewGroupTopologyIfNeeded();
	return true;
}

void FSkeletalMeshEditingCacheSelector::SetActiveSubmeshMapping(const FDynamicSubmesh3* InSubmeshMapping)
{
	ActiveSubmeshMapping = InSubmeshMapping;
}



// ============================================================================
// Editing-mesh topology overrides
// ============================================================================

void FSkeletalMeshEditingCacheSelector::InvalidateEditingMeshCaches()
{
	EditingGroupTopology.Reset();
}

const FGroupTopology* FSkeletalMeshEditingCacheSelector::GetEditingMeshGroupTopology()
{
	if (!EditingGroupTopology.IsValid() && EditingMesh.IsValid())
	{
		EditingGroupTopology = MakePimpl<FGroupTopology>(EditingMesh->GetMeshPtr(), true);
	}
	return EditingGroupTopology.Get();
}

void FSkeletalMeshEditingCacheSelector::BindPreviewMeshChangedHandler()
{
	// The base class lazily rebuilds a plain group topology after this handler resets it. Rebuilding ours in the same
	// callback means every GetGroupTopology() caller, including base class internals and transformers, sees ours.
	TargetMesh->OnMeshChanged().Remove(TargetMesh_OnMeshChangedHandle);
	TargetMesh_OnMeshChangedHandle = TargetMesh->OnMeshChanged().AddLambda([this](UDynamicMesh*, FDynamicMeshChangeInfo ChangeInfo)
	{
		InvalidateOnMeshChange(ChangeInfo);
		RebuildPreviewGroupTopologyIfNeeded();
	});
}

void FSkeletalMeshEditingCacheSelector::RebuildPreviewGroupTopologyIfNeeded()
{
	if (GroupTopology.IsValid() || !TargetMesh.IsValid())
	{
		return;
	}

	// Read the cache's submesh rather than ActiveSubmeshMapping: the preview mesh is replaced before
	// OnIsolationChanged updates ActiveSubmeshMapping.
	const USkeletalMeshEditingCache* Cache = WeakEditingCache.Get();
	const FDynamicSubmesh3* IsolationSubmesh = Cache ? Cache->GetIsolationSubmesh() : nullptr;
	if (!IsolationSubmesh)
	{
		return;
	}

	const FGroupTopology* EditingTopology = GetEditingMeshGroupTopology();
	if (!EditingTopology)
	{
		return;
	}

	// Isolation drops the group edges between excluded groups, which can demote editing corners on the isolation
	// border and merge their group edges. The deformer treats corners as fixed group edge endpoints, so losing them
	// would make isolated edits deform differently from non-isolated ones.
	TSet<int32> PreviewCornerVertexIDs;
	PreviewCornerVertexIDs.Reserve(EditingTopology->Corners.Num());
	for (const FGroupTopology::FCorner& Corner : EditingTopology->Corners)
	{
		const int32 PreviewVertexID = IsolationSubmesh->MapVertexToSubmesh(Corner.VertexID);
		if (PreviewVertexID != FDynamicMesh3::InvalidID)
		{
			PreviewCornerVertexIDs.Add(PreviewVertexID);
		}
	}

	constexpr bool bAutoBuild = false;
	GroupTopology = MakePimpl<FGroupTopology>(TargetMesh->GetMeshPtr(), bAutoBuild);
	GroupTopology->RebuildTopologyWithSpecificExtraCorners(PreviewCornerVertexIDs);
}

void FSkeletalMeshEditingCacheSelector::InitializeSelectionFromPredicate(
	FGeometrySelection& SelectionInOut,
	TFunctionRef<bool(FGeoSelectionID)> SelectionIDPredicate,
	EInitializeSelectionMode InitializeMode,
	const FGeometrySelection* ReferenceSelection)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::InitializeSelectionFromPredicate(SelectionInOut, SelectionIDPredicate, InitializeMode, ReferenceSelection);
		return;
	}

	if (InitializeMode != EInitializeSelectionMode::All && !ensure(ReferenceSelection != nullptr))
	{
		return;
	}

	const FGroupTopology* PreviewTopology = FBaseDynamicMeshSelector::GetGroupTopology();
	const FGroupTopology* EditingTopology = GetEditingMeshGroupTopology();

	FGeometrySelection PreviewReference;
	const FGeometrySelection* PreviewRefPtr = nullptr;
	if (ReferenceSelection)
	{
		PreviewReference = RemapSelectionToPreviewMesh(*ReferenceSelection, ActiveSubmeshMapping, PreviewTopology, ERemapSelectionMode::SelectionOnly);
		PreviewRefPtr = &PreviewReference;
	}

	// User predicate expects editing-mesh IDs; the base class iterates preview-mesh IDs.
	auto WrappedPredicate = [&](FGeoSelectionID PreviewID) -> bool
	{
		FGeoSelectionID EditingID = RemapPreviewIDToEditingMesh(PreviewID, SelectionInOut.TopologyType, SelectionInOut.ElementType,
			ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), EditingTopology);
		return SelectionIDPredicate(EditingID);
	};

	FGeometrySelection PreviewOut;
	PreviewOut.InitializeTypes(SelectionInOut.ElementType, SelectionInOut.TopologyType);
	FBaseDynamicMeshSelector::InitializeSelectionFromPredicate(PreviewOut, WrappedPredicate, InitializeMode, PreviewRefPtr);

	TArray<uint64> EditingIDs = PreviewOut.Selection.Array();
	RemapPreviewIDsToEditingMesh(EditingIDs, SelectionInOut.TopologyType, SelectionInOut.ElementType,
		ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), EditingTopology);
	SelectionInOut.Selection.Append(EditingIDs);
}

void FSkeletalMeshEditingCacheSelector::UpdateSelectionFromSelection(
	const FGeometrySelection& FromSelection,
	bool bAllowConversion,
	FGeometrySelectionEditor& SelectionEditor,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionDelta* SelectionDelta)
{
	if (IsLockable() && IsLocked())
	{
		return;
	}

	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::UpdateSelectionFromSelection(FromSelection, bAllowConversion, SelectionEditor, UpdateConfig, SelectionDelta);
		return;
	}

	const FGroupTopology* PreviewTopology = FBaseDynamicMeshSelector::GetGroupTopology();
	const FGroupTopology* EditingTopology = GetEditingMeshGroupTopology();

	FGeometrySelection PreviewFromSelection = RemapSelectionToPreviewMesh(FromSelection, ActiveSubmeshMapping, PreviewTopology, ERemapSelectionMode::SelectionOnly);
	FGeometrySelection PreviewCurrentSelection = RemapSelectionToPreviewMesh(SelectionEditor.GetSelection(), ActiveSubmeshMapping, PreviewTopology, ERemapSelectionMode::SelectionOnly);
	FGeometrySelectionEditor TempEditor;
	TempEditor.Initialize(&PreviewCurrentSelection, SelectionEditor.GetQueryConfig(), SelectionEditor.GetIsTopologyIDFilteringEnabled());

	FGeometrySelectionDelta TempDelta;
	FBaseDynamicMeshSelector::UpdateSelectionFromSelection(PreviewFromSelection, bAllowConversion, TempEditor, UpdateConfig, &TempDelta);

	if (TempDelta.IsEmpty())
	{
		return;
	}

	TArray<uint64> EditingSpaceIDs = PreviewCurrentSelection.Selection.Array();
	RemapPreviewIDsToEditingMesh(EditingSpaceIDs, SelectionEditor.GetTopologyType(), SelectionEditor.GetElementType(),
		ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), EditingTopology);
	UpdateSelectionWithNewElements(&SelectionEditor, EGeometrySelectionChangeType::Replace, EditingSpaceIDs, SelectionDelta);
}

bool FSkeletalMeshEditingCacheSelector::ConvertSelection(
	const FGeometrySelection& FromSelectionIn,
	FGeometrySelection& ToSelectionOut,
	const EEnumerateSelectionConversionParams ConversionParams)
{
	if (!ActiveSubmeshMapping)
	{
		return FBaseDynamicMeshSelector::ConvertSelection(FromSelectionIn, ToSelectionOut, ConversionParams);
	}

	const FGroupTopology* PreviewTopology = FBaseDynamicMeshSelector::GetGroupTopology();
	FGeometrySelection PreviewFrom = RemapSelectionToPreviewMesh(FromSelectionIn, ActiveSubmeshMapping, PreviewTopology, ERemapSelectionMode::SelectionOnly);
	FGeometrySelection PreviewTo;
	PreviewTo.InitializeTypes(ToSelectionOut.ElementType, ToSelectionOut.TopologyType);

	const bool bResult = FBaseDynamicMeshSelector::ConvertSelection(PreviewFrom, PreviewTo, ConversionParams);

	TArray<uint64> EditingIDs = PreviewTo.Selection.Array();
	RemapPreviewIDsToEditingMesh(EditingIDs, ToSelectionOut.TopologyType, ToSelectionOut.ElementType,
		ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), GetEditingMeshGroupTopology());
	ToSelectionOut.Selection.Append(EditingIDs);
	return bResult;
}

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
void FSkeletalMeshEditingCacheSelector::UpdateSoftSelection(
	FGeometrySelection& Selection,
	const FUpdateSoftSelectionConfig& InSoftSelectionConfig)
{
	if (!ActiveSubmeshMapping)
	{
		// No isolation — IDs match, base class runs Dijkstra on preview mesh (= editing mesh topology)
		FBaseDynamicMeshSelector::UpdateSoftSelection(Selection, InSoftSelectionConfig);
		return;
	}

	// With isolation: remap selection to preview space, run Dijkstra on preview mesh, remap results back
	FGeometrySelection PreviewSelection = RemapSelectionToPreviewMesh(Selection, ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);
	FBaseDynamicMeshSelector::UpdateSoftSelection(PreviewSelection, InSoftSelectionConfig);

	// Remap soft-selected vertex IDs from preview space back to editing space
	Selection.SoftSelectedVertices.Reset();
	for (const TPair<uint64, double>& Pair : PreviewSelection.SoftSelectedVertices)
	{
		int32 PreviewVID = static_cast<int32>(FGeoSelectionID(Pair.Key).GeometryID);
		int32 EditingVID = RemapVertexToEditingMesh(PreviewVID);
		if (EditingVID != FDynamicMesh3::InvalidID)
		{
			FGeoSelectionID EditingSoftID = RemapPreviewIDToEditingMesh(FGeoSelectionID(Pair.Key), Selection.TopologyType, EGeometryElementType::Vertex,
				ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), GetEditingMeshGroupTopology());
			Selection.SoftSelectedVertices.Add(EditingSoftID.Encoded(), Pair.Value);
		}
	}
}
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS


// ============================================================================
// Rendering overrides (remap editing IDs to preview IDs, then use base/preview mesh)
// ============================================================================

TScriptInterface<IGeometrySelectionVisualizer> FSkeletalMeshEditingCacheSelector::CreateVisualizer(UObject* Outer, UWorld* World)
{
	TScriptInterface<IGeometrySelectionVisualizer> Visualizer = FBaseDynamicMeshSelector::CreateVisualizer(Outer, World);
	IGeometrySelectionVisualizer* VisualizerInterface = Visualizer.GetInterface();
	USkeletalMeshEditingCache* EditingCache = WeakEditingCache.Get();
	if (VisualizerInterface != nullptr && EditingCache != nullptr)
	{
		VisualizerInterface->SetMeshComponent(EditingCache->GetPreviewMeshComponent());
	}
	return Visualizer;
}

void FSkeletalMeshEditingCacheSelector::UpdateVisualizerSelection(
	IGeometrySelectionVisualizer* InVisualizer, const FGeometrySelection& Selection)
{
	if (ActiveSubmeshMapping == nullptr)
	{
		FBaseDynamicMeshSelector::UpdateVisualizerSelection(InVisualizer, Selection);
		return;
	}

	FGeometrySelection PreviewSelection = RemapSelectionToPreviewMesh(
		Selection, ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology());
	FBaseDynamicMeshSelector::UpdateVisualizerSelection(InVisualizer, PreviewSelection);
}

void FSkeletalMeshEditingCacheSelector::UpdateVisualizerHover(
	IGeometrySelectionVisualizer* InVisualizer,
	const TOptional<FInputDeviceRayQueryInfo>& HoverRayInfo,
	const FGeometrySelection& CurrentSelection)
{
	if (ActiveSubmeshMapping == nullptr)
	{
		FBaseDynamicMeshSelector::UpdateVisualizerHover(InVisualizer, HoverRayInfo, CurrentSelection);
		return;
	}

	FGeometrySelection PreviewCurrentSelection = RemapSelectionToPreviewMesh(
		CurrentSelection, ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);
	FBaseDynamicMeshSelector::UpdateVisualizerHover(InVisualizer, HoverRayInfo, PreviewCurrentSelection);
}

void FSkeletalMeshEditingCacheSelector::AccumulateSelectionBounds(
	const FGeometrySelection& Selection,
	FGeometrySelectionBounds& BoundsInOut,
	bool bTransformToWorld)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::AccumulateSelectionBounds(Selection, BoundsInOut, bTransformToWorld);
		return;
	}

	FGeometrySelection PreviewSelection = RemapSelectionToPreviewMesh(Selection, ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);

	FTransform UseTransform = bTransformToWorld ? GetLocalToWorldTransform() : FTransform::Identity;
	FAxisAlignedBox3d TargetWorldBounds = FAxisAlignedBox3d::Empty();
	int32 ElementCount = 0;

	if (PreviewSelection.TopologyType == EGeometryTopologyType::Polygroup)
	{
		TargetMesh->ProcessMesh([&](const FDynamicMesh3& SourceMesh)
		{
			EnumeratePolygroupSelectionVertices(PreviewSelection, SourceMesh, FBaseDynamicMeshSelector::GetGroupTopology(), UseTransform,
				[&](uint32 VertexID, const FVector3d& Position) { TargetWorldBounds.Contain(Position); ElementCount++; });
		});
	}
	else
	{
		TargetMesh->ProcessMesh([&](const FDynamicMesh3& SourceMesh)
		{
			EnumerateTriangleSelectionVertices(PreviewSelection, SourceMesh, &UseTransform,
				[&](uint32 VertexID, const FVector3d& Position) { TargetWorldBounds.Contain(Position); ElementCount++; });
		});
	}

	if (ElementCount > 0)
	{
		BoundsInOut.WorldBounds.Contain(TargetWorldBounds);
	}
}

void FSkeletalMeshEditingCacheSelector::GetSelectionFrame(
	const FGeometrySelection& Selection,
	FFrame3d& SelectionFrame,
	bool bTransformToWorld)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::GetSelectionFrame(Selection, SelectionFrame, bTransformToWorld);
		return;
	}

	FGeometrySelection PreviewSelection = RemapSelectionToPreviewMesh(Selection, ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);

	if (PreviewSelection.TopologyType == EGeometryTopologyType::Polygroup)
	{
		const FGroupTopology* Topology = FBaseDynamicMeshSelector::GetGroupTopology();
		FGroupTopologySelection TopoSelection;
		TargetMesh->ProcessMesh([&](const FDynamicMesh3& SourceMesh)
		{
			ConvertPolygroupSelectionToTopologySelection(PreviewSelection, SourceMesh, Topology, TopoSelection);
		});
		SelectionFrame = Topology->GetSelectionFrame(TopoSelection);
	}
	else
	{
		TargetMesh->ProcessMesh([&](const FDynamicMesh3& SourceMesh)
		{
			GetTriangleSelectionFrame(PreviewSelection, SourceMesh, SelectionFrame);
		});
	}

	if (bTransformToWorld)
	{
		SelectionFrame.Transform(GetLocalToWorldTransform());
	}
}


// ============================================================================
// Raycast overrides (base hits preview mesh, remap output IDs to editing space)
// ============================================================================

void FSkeletalMeshEditingCacheSelector::UpdateSelectionViaRaycast(
	const FInputDeviceRayQueryInfo& RayInfo,
	FGeometrySelectionEditor& SelectionEditor,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::UpdateSelectionViaRaycast(RayInfo, SelectionEditor, UpdateConfig, ResultOut);
		return;
	}

	if (IsLockable() && IsLocked())
	{
		return;
	}

	FGeometrySelection TempSelection = RemapSelectionToPreviewMesh(
		SelectionEditor.GetSelection(), ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);
	FGeometrySelectionEditor TempEditor;
	TempEditor.Initialize(&TempSelection, SelectionEditor.GetQueryConfig(), SelectionEditor.GetIsTopologyIDFilteringEnabled());

	FGeometrySelectionUpdateResult TempResult;
	FBaseDynamicMeshSelector::UpdateSelectionViaRaycast(RayInfo, TempEditor, UpdateConfig, TempResult);

	ResultOut.bSelectionModified = TempResult.bSelectionModified;
	ResultOut.bSelectionMissed = TempResult.bSelectionMissed;
	if (!TempResult.bSelectionMissed)
	{
		TArray<uint64> EditingSpaceIDs = TempSelection.Selection.Array();
		RemapPreviewIDsToEditingMesh(EditingSpaceIDs,
			SelectionEditor.GetTopologyType(), SelectionEditor.GetElementType(),
			ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), GetEditingMeshGroupTopology());

		const bool bMeshEdgeSelection =
			SelectionEditor.GetTopologyType() == EGeometryTopologyType::Triangle && SelectionEditor.GetElementType() == EGeometryElementType::Edge;
		if (bMeshEdgeSelection)
		{
			EditingMesh->ProcessMesh([&EditingSpaceIDs, PickedTriEdgeElements = EditingSpaceIDs](const FDynamicMesh3& InMesh)
			{
				for (const uint64 PickedTriEdgeElement : PickedTriEdgeElements)
				{
					AppendOtherTriEdgeIDs(InMesh, PickedTriEdgeElement, EditingSpaceIDs);
				}
			});
		}

		UpdateSelectionWithNewElements(
			&SelectionEditor, EGeometrySelectionChangeType::Replace,
			EditingSpaceIDs, &ResultOut.SelectionDelta);
	}
}

void FSkeletalMeshEditingCacheSelector::GetSelectionPreviewForRaycast(
	const FInputDeviceRayQueryInfo& RayInfo,
	FGeometrySelectionEditor& PreviewEditor)
{
}

void FSkeletalMeshEditingCacheSelector::UpdateSelectionViaShape(
	const FWorldShapeQueryInfo& ShapeInfo,
	FGeometrySelectionEditor& SelectionEditor,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::UpdateSelectionViaShape(ShapeInfo, SelectionEditor, UpdateConfig, ResultOut);
		return;
	}

	// Shape-select into temp selection in preview-space, then remap and apply.
	// Seed with current selection remapped to preview space so removal deltas work.
	FGeometrySelection TempSelection = RemapSelectionToPreviewMesh(
		SelectionEditor.GetSelection(), ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);
	FGeometrySelectionEditor TempEditor;
	TempEditor.Initialize(&TempSelection, SelectionEditor.GetQueryConfig(), SelectionEditor.GetIsTopologyIDFilteringEnabled());

	FGeometrySelectionUpdateResult TempResult;
	FBaseDynamicMeshSelector::UpdateSelectionViaShape(ShapeInfo, TempEditor, UpdateConfig, TempResult);

	ResultOut.bSelectionModified = TempResult.bSelectionModified;
	ResultOut.bSelectionMissed = TempResult.bSelectionMissed;
	if (!TempResult.bSelectionMissed)
	{
		TArray<uint64> EditingSpaceIDs = TempSelection.Selection.Array();
		RemapPreviewIDsToEditingMesh(EditingSpaceIDs,
			SelectionEditor.GetTopologyType(), SelectionEditor.GetElementType(),
			ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), GetEditingMeshGroupTopology());

		UpdateSelectionWithNewElements(
			&SelectionEditor, EGeometrySelectionChangeType::Replace,
			EditingSpaceIDs, &ResultOut.SelectionDelta);
	}
}

void FSkeletalMeshEditingCacheSelector::UpdateSelectionViaRectangleMarquee(
	const FRectangleMarqueeQueryInfo& RectangleMarqueeInfo,
	FGeometrySelectionEditor& SelectionEditor,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::UpdateSelectionViaRectangleMarquee(RectangleMarqueeInfo, SelectionEditor, UpdateConfig, ResultOut);
		return;
	}

	FGeometrySelection TempSelection = RemapSelectionToPreviewMesh(
		SelectionEditor.GetSelection(), ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);
	FGeometrySelectionEditor TempEditor;
	TempEditor.Initialize(&TempSelection, SelectionEditor.GetQueryConfig(), SelectionEditor.GetIsTopologyIDFilteringEnabled());

	FGeometrySelectionUpdateResult TempResult;
	FBaseDynamicMeshSelector::UpdateSelectionViaRectangleMarquee(RectangleMarqueeInfo, TempEditor, UpdateConfig, TempResult);

	ResultOut.bSelectionModified = TempResult.bSelectionModified;
	ResultOut.bSelectionMissed = TempResult.bSelectionMissed;
	if (TempResult.bSelectionModified)
	{
		TArray<uint64> EditingSpaceIDs = TempSelection.Selection.Array();
		RemapPreviewIDsToEditingMesh(EditingSpaceIDs,
			SelectionEditor.GetTopologyType(), SelectionEditor.GetElementType(),
			ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), GetEditingMeshGroupTopology());

		UpdateSelectionWithNewElements(
			&SelectionEditor, EGeometrySelectionChangeType::Replace,
			EditingSpaceIDs, &ResultOut.SelectionDelta);
	}
}

void FSkeletalMeshEditingCacheSelector::UpdateSelectionViaPolyLassoMarquee(
	const FPolyLassoMarqueeQueryInfo& PolyLassoMarqueeInfo,
	FGeometrySelectionEditor& SelectionEditor,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::UpdateSelectionViaPolyLassoMarquee(PolyLassoMarqueeInfo, SelectionEditor, UpdateConfig, ResultOut);
		return;
	}

	FGeometrySelection TempSelection = RemapSelectionToPreviewMesh(
		SelectionEditor.GetSelection(), ActiveSubmeshMapping, FBaseDynamicMeshSelector::GetGroupTopology(), ERemapSelectionMode::SelectionOnly);
	FGeometrySelectionEditor TempEditor;
	TempEditor.Initialize(&TempSelection, SelectionEditor.GetQueryConfig(), SelectionEditor.GetIsTopologyIDFilteringEnabled());

	FGeometrySelectionUpdateResult TempResult;
	FBaseDynamicMeshSelector::UpdateSelectionViaPolyLassoMarquee(PolyLassoMarqueeInfo, TempEditor, UpdateConfig, TempResult);

	ResultOut.bSelectionModified = TempResult.bSelectionModified;
	ResultOut.bSelectionMissed = TempResult.bSelectionMissed;
	if (TempResult.bSelectionModified)
	{
		TArray<uint64> EditingSpaceIDs = TempSelection.Selection.Array();
		RemapPreviewIDsToEditingMesh(EditingSpaceIDs,
			SelectionEditor.GetTopologyType(), SelectionEditor.GetElementType(),
			ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), GetEditingMeshGroupTopology());

		UpdateSelectionWithNewElements(
			&SelectionEditor, EGeometrySelectionChangeType::Replace,
			EditingSpaceIDs, &ResultOut.SelectionDelta);
	}
}

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
void FSkeletalMeshEditingCacheSelector::UpdateSelectionViaLoop(
	uint64 FromElement,
	uint64 ToElement,
	FGeometrySelectionEditor& SelectionEditor,
	FGeometrySelectionUpdateResult& ResultOut)
{
	if (!ActiveSubmeshMapping)
	{
		FBaseDynamicMeshSelector::UpdateSelectionViaLoop(FromElement, ToElement, SelectionEditor, ResultOut);
		return;
	}

	ResultOut.bSelectionModified = false;
	ResultOut.bSelectionMissed = true;

	const FGroupTopology* PreviewTopology = FBaseDynamicMeshSelector::GetGroupTopology();
	if ((IsLockable() && IsLocked()) || PreviewTopology == nullptr)
	{
		return;
	}

	// Walk the isolated preview mesh so the loop stops at hidden geometry. Its group topology keeps the editing mesh
	// corners, so its group edges match the editing ones.
	const auto RemapElementToPreviewMesh = [this, PreviewTopology, &SelectionEditor](uint64 InElement) -> TOptional<uint64>
	{
		FGeometrySelection ElementSelection;
		ElementSelection.InitializeTypes(SelectionEditor.GetSelection());
		ElementSelection.Selection.Add(InElement);
		const FGeometrySelection PreviewSelection = RemapSelectionToPreviewMesh(ElementSelection, ActiveSubmeshMapping, PreviewTopology, ERemapSelectionMode::SelectionOnly);
		return PreviewSelection.IsEmpty() ? TOptional<uint64>() : TOptional<uint64>(*PreviewSelection.Selection.CreateConstIterator());
	};
	const TOptional<uint64> PreviewFromElement = RemapElementToPreviewMesh(FromElement);
	const TOptional<uint64> PreviewToElement = RemapElementToPreviewMesh(ToElement);
	if (PreviewFromElement.IsSet() == false || PreviewToElement.IsSet() == false)
	{
		return;
	}

	// Start from the current selection so the loop skips elements selected under another ID
	FGeometrySelection PreviewLoopSelection = RemapSelectionToPreviewMesh(
		SelectionEditor.GetSelection(), ActiveSubmeshMapping, PreviewTopology, ERemapSelectionMode::SelectionOnly);
	bool bFoundLoop = false;
	TargetMesh->ProcessMesh([PreviewTopology, &PreviewFromElement, &PreviewToElement, &PreviewLoopSelection, &bFoundLoop](const FDynamicMesh3& InPreviewMesh)
	{
		bFoundLoop = AddElementLoopToSelection(InPreviewMesh, *PreviewTopology, PreviewFromElement.GetValue(), PreviewToElement.GetValue(), PreviewLoopSelection);
	});

	if (bFoundLoop)
	{
		TArray<uint64> EditingSpaceIDs = PreviewLoopSelection.Selection.Array();
		RemapPreviewIDsToEditingMesh(EditingSpaceIDs, SelectionEditor.GetTopologyType(), SelectionEditor.GetElementType(),
			ActiveSubmeshMapping, TargetMesh.Get(), EditingMesh.Get(), GetEditingMeshGroupTopology());
		ResultOut.bSelectionModified = SelectionEditor.Select(EditingSpaceIDs, ResultOut.SelectionDelta);
		ResultOut.bSelectionMissed = false;
	}
}
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS


// ============================================================================
// ID Remapping Helpers
// ============================================================================

int32 FSkeletalMeshEditingCacheSelector::RemapVertexToEditingMesh(int32 PreviewVertexID) const
{
	return ActiveSubmeshMapping ? ActiveSubmeshMapping->MapVertexToBaseMesh(PreviewVertexID) : PreviewVertexID;
}

int32 FSkeletalMeshEditingCacheSelector::RemapTriangleToEditingMesh(int32 PreviewTriangleID) const
{
	return ActiveSubmeshMapping ? ActiveSubmeshMapping->MapTriangleToBaseMesh(PreviewTriangleID) : PreviewTriangleID;
}

int32 FSkeletalMeshEditingCacheSelector::RemapEdgeToEditingMesh(int32 PreviewEdgeID) const
{
	return ActiveSubmeshMapping ? ActiveSubmeshMapping->MapEdgeToBaseMesh(PreviewEdgeID) : PreviewEdgeID;
}

int32 FSkeletalMeshEditingCacheSelector::RemapVertexToPreviewMesh(int32 EditingVertexID) const
{
	return ActiveSubmeshMapping ? ActiveSubmeshMapping->MapVertexToSubmesh(EditingVertexID) : EditingVertexID;
}

int32 FSkeletalMeshEditingCacheSelector::RemapTriangleToPreviewMesh(int32 EditingTriangleID) const
{
	return ActiveSubmeshMapping ? ActiveSubmeshMapping->MapTriangleToSubmesh(EditingTriangleID) : EditingTriangleID;
}


// ============================================================================
// Isolation Change Handling
// ============================================================================

void FSkeletalMeshEditingCacheSelector::HandleIsolationChanged()
{
	USkeletalMeshEditingCache* Cache = WeakEditingCache.Get();
	ActiveSubmeshMapping = Cache ? Cache->GetIsolationSubmesh() : nullptr;
	// Base class spatial caches and NotifyGeometryModified() are already handled by
	// TargetMesh->OnMeshChanged, which fires when RebuildPreviewMesh replaces the preview mesh content.
}


// ============================================================================
// Transformation
// ============================================================================

IGeometrySelectionTransformer* FSkeletalMeshEditingCacheSelector::InitializeTransformation(const FGeometrySelection& Selection)
{
	check(!ActiveTransformer);

	if (Selection.TopologyType == EGeometryTopologyType::Polygroup)
	{
		auto Transformer = MakeShared<FSkeletalMeshEditingCachePolygroupTransformer>();
		Transformer->IsolationSubmeshMapping = ActiveSubmeshMapping;
		Transformer->PreviewGroupTopology = FBaseDynamicMeshSelector::GetGroupTopology();
		Transformer->OnEndTransformFunc = [this, PolygroupTransformer = &Transformer.Get()](IToolsContextTransactionsAPI*)
		{
			CommitMeshTransform(PolygroupTransformer->GetTransformedEditingMeshVertices());
		};
		ActiveTransformer = Transformer;
	}
	else
	{
		auto Transformer = MakeShared<FSkeletalMeshEditingCacheSelectionTransformer>();
		Transformer->IsolationSubmeshMapping = ActiveSubmeshMapping;
		Transformer->PreviewGroupTopology = FBaseDynamicMeshSelector::GetGroupTopology();
		Transformer->OnEndTransformFunc = [this, SelectionTransformer = &Transformer.Get()](IToolsContextTransactionsAPI*)
		{
			CommitMeshTransform(SelectionTransformer->GetTransformedEditingMeshVertices());
		};
		ActiveTransformer = Transformer;
	}

	ActiveTransformer->bEnableSelectionTransformDrawing = false;
	ActiveTransformer->Initialize(this);
	return ActiveTransformer.Get();
}

void FSkeletalMeshEditingCacheSelector::ShutdownTransformation(IGeometrySelectionTransformer* Transformer)
{
	ActiveTransformer.Reset();
}

void FSkeletalMeshEditingCacheSelector::CommitMeshTransform(const TArray<int32>& TransformedEditingMeshVertices)
{
	USkeletalMeshEditingCache* Cache = WeakEditingCache.Get();
	if (!Cache)
	{
		return;
	}

	TGuardValue<bool> VertexOnlyEditGuard(bCommittingVertexOnlyEdit, true);

	FName MorphTargetName = GetEditingMorphTargetFunc ? GetEditingMorphTargetFunc() : NAME_None;
	// TargetMesh is the preview mesh — pass it to HandleGeometryUpdate which unposes changes back to editing mesh
	TargetMesh->ProcessMesh([&](const FDynamicMesh3& PreviewMesh)
	{
		Cache->HandleGeometryUpdate(PreviewMesh, MorphTargetName, &TransformedEditingMeshVertices);
	});
}


// ============================================================================
// Factory
// ============================================================================

void FSkeletalMeshEditingCacheSelectorFactory::Init(USkeletalMeshModelingToolsEditorMode* InEditorMode)
{
	WeakEditorMode = InEditorMode;
}

bool FSkeletalMeshEditingCacheSelectorFactory::CanBuildForTarget(FGeometryIdentifier TargetIdentifier) const
{
	if (USkeletalMeshModelingToolsEditorMode* EditorMode = WeakEditorMode.Get())
	{
		if (EditorMode->GetCurrentEditingCache())
		{
			return true;
		}
	}
	return false;
}

TUniquePtr<IGeometrySelector> FSkeletalMeshEditingCacheSelectorFactory::BuildForTarget(FGeometryIdentifier TargetIdentifier) const
{
	USkeletalMeshModelingToolsEditorMode* EditorMode = WeakEditorMode.Get();
	check(EditorMode);
	USkeletalMeshEditingCache* Cache = EditorMode->GetCurrentEditingCache();
	check(Cache);

	TUniquePtr<FSkeletalMeshEditingCacheSelector> Selector = MakeUnique<FSkeletalMeshEditingCacheSelector>();

	TWeakObjectPtr<USkeletalMeshModelingToolsEditorMode> WeakMode = EditorMode;
	Selector->InitializeFromEditingCache(
		TargetIdentifier,
		Cache,
		[WeakMode]() { return WeakMode.IsValid() ? WeakMode->GetEditingMorphTarget() : NAME_None; }
	);

	return Selector;
}
