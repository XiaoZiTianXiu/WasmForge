// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshElementSelectionMechanic.h"

#include "BaseBehaviors/DoubleClickBehavior.h"
#include "BaseBehaviors/MouseHoverBehavior.h"
#include "BaseBehaviors/SingleClickOrDragBehavior.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Components/PrimitiveComponent.h"
#include "ContextObjectStore.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "GroupTopology.h"
#include "InteractiveTool.h"
#include "InteractiveToolManager.h"
#include "Selection/DynamicMeshElementLoopSelection.h"
#include "Selection/DynamicMeshElementSelectionMechanicContextObject.h"
#include "Selection/DynamicMeshSelectables.h"
#include "Selection/DynamicMeshSelectionVisibilityBufferCache.h"
#include "Selection/DynamicMeshSelectionVisualizer.h"
#include "Selection/DynamicMeshElementSelectionUserSettings.h"
#include "Selections/GeometrySelectionUtil.h"
#include "UDynamicMesh.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DynamicMeshElementSelectionMechanic)

#define LOCTEXT_NAMESPACE "UDynamicMeshElementSelectionMechanic"

using namespace UE::Geometry;

namespace DynamicMeshElementSelectionMechanicLocals
{

constexpr int ShiftModifierID = 1;
constexpr int CtrlModifierID = 2;

[[nodiscard]] static TOptional<FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery> MakeDragMarqueeQuery(
	EDynamicMeshElementSelectionDragTool InDragTool,
	const TArray<FInputDeviceRay>& InDeviceRays,
	const FViewCameraState& InCameraState,
	bool bInIncludeOccluded)
{
	if (InDragTool == EDynamicMeshElementSelectionDragTool::RectangleMarquee && InDeviceRays.Num() >= 2)
	{
		return FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery::MakeRectangle(InDeviceRays[0], InDeviceRays.Last(), InCameraState, bInIncludeOccluded);
	}

	if (InDragTool == EDynamicMeshElementSelectionDragTool::PolyLassoMarquee && InDeviceRays.Num() >= 3)
	{
		return FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery::MakePolyLasso(InDeviceRays, InCameraState, bInIncludeOccluded);
	}

	return {};
}

[[nodiscard]] static UDynamicMeshElementSelectionMechanicContextObject* FindContextObject(const UInteractiveTool* InParentTool)
{
	if (InParentTool == nullptr)
	{
		return nullptr;
	}

	const UInteractiveToolManager* ToolManager = InParentTool->GetToolManager();
	if (ToolManager == nullptr || ToolManager->GetContextObjectStore() == nullptr)
	{
		return nullptr;
	}

	return ToolManager->GetContextObjectStore()->FindContext<UDynamicMeshElementSelectionMechanicContextObject>();
}

/** @return true if both IDs name the same element, matching polygroup edges and faces by their topology ID like FGeometrySelectionEditor does */
[[nodiscard]] static bool IsSameElement(const FGeometrySelection& InSelection, uint64 InElementA, uint64 InElementB)
{
	const bool bMatchTopologyID = InSelection.TopologyType == EGeometryTopologyType::Polygroup && InSelection.ElementType != EGeometryElementType::Vertex;
	return bMatchTopologyID ? FGeoSelectionID(InElementA).TopologyID == FGeoSelectionID(InElementB).TopologyID : InElementA == InElementB;
}

[[nodiscard]] static bool IsElementSelected(const FGeometrySelection& InSelection, uint64 InElement)
{
	for (const uint64 SelectedElement : InSelection.Selection)
	{
		if (IsSameElement(InSelection, SelectedElement, InElement))
		{
			return true;
		}
	}
	return false;
}

[[nodiscard]] static bool HasMultiplePolygroups(const FDynamicMesh3& InMesh)
{
	if (InMesh.HasTriangleGroups() == false)
	{
		return false;
	}

	TOptional<int32> FirstGroupID;
	for (const int32 TriangleID : InMesh.TriangleIndicesItr())
	{
		const int32 GroupID = InMesh.GetTriangleGroup(TriangleID);
		if (FirstGroupID.IsSet() == false)
		{
			FirstGroupID = GroupID;
		}
		else if (GroupID != FirstGroupID.GetValue())
		{
			return true;
		}
	}
	return false;
}

} // namespace DynamicMeshElementSelectionMechanicLocals

using namespace DynamicMeshElementSelectionMechanicLocals;

UDynamicMeshElementSelectionMechanic::UDynamicMeshElementSelectionMechanic()
{
	Selection.InitializeTypes(EGeometryElementType::Vertex, EGeometryTopologyType::Triangle);
}

UDynamicMeshElementSelectionMechanic::~UDynamicMeshElementSelectionMechanic() = default;

void UDynamicMeshElementSelectionMechanic::Setup(UInteractiveTool* InParentTool)
{
	UInteractionMechanic::Setup(InParentTool);

	ClickOrDragBehavior = NewObject<USingleClickOrDragInputBehavior>();
	ClickOrDragBehavior->Initialize(this, this);
	ClickOrDragBehavior->Modifiers.RegisterModifier(ShiftModifierID, FInputDeviceState::IsShiftKeyDown);
	ClickOrDragBehavior->Modifiers.RegisterModifier(CtrlModifierID, FInputDeviceState::IsCtrlKeyDown);
	InParentTool->AddInputBehavior(ClickOrDragBehavior, this);

	HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(ShiftModifierID, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(CtrlModifierID, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	InParentTool->AddInputBehavior(HoverBehavior, this);

	DoubleClickBehavior = NewObject<ULocalDoubleClickInputBehavior>(this);
	DoubleClickBehavior->Initialize();
	DoubleClickBehavior->SetDefaultPriority(FInputCapturePriority().ApplyBindingComplexity(1));
	DoubleClickBehavior->Modifiers.RegisterModifier(ShiftModifierID, FInputDeviceState::IsShiftKeyDown);
	DoubleClickBehavior->Modifiers.RegisterModifier(CtrlModifierID, FInputDeviceState::IsCtrlKeyDown);
	DoubleClickBehavior->OnUpdateModifierStateFunc = [this](int InModifierID, bool bInIsOn)
	{
		OnUpdateModifierState(InModifierID, bInIsOn);
	};
	DoubleClickBehavior->IsHitByClickFunc = [this](const FInputDeviceRay& InClickPos)
	{
		return IsHitByClick(InClickPos);
	};
	DoubleClickBehavior->OnClickedFunc = [this](const FInputDeviceRay& InClickPos)
	{
		OnDoubleClicked(InClickPos);
	};
	InParentTool->AddInputBehavior(DoubleClickBehavior, this);

	UDynamicMeshElementSelectionUserSettings* SavedSettings = GetMutableDefault<UDynamicMeshElementSelectionUserSettings>();
	SavedSettings->OnSelectionSettingsChanged.AddUObject(this, &UDynamicMeshElementSelectionMechanic::HandleSavedSelectionSettingsChanged);
	SavedSettings->OnDisplaySettingsChanged.AddUObject(this, &UDynamicMeshElementSelectionMechanic::HandleSavedDisplaySettingsChanged);

	if (UDynamicMeshElementSelectionMechanicContextObject* ContextObject = FindContextObject(InParentTool))
	{
		ContextObject->AddMechanic(this);
	}
}

void UDynamicMeshElementSelectionMechanic::Shutdown()
{
	if (UDynamicMeshElementSelectionMechanicContextObject* ContextObject = FindContextObject(GetParentTool()))
	{
		ContextObject->RemoveMechanic(this);
	}

	UDynamicMeshElementSelectionUserSettings* SavedSettings = GetMutableDefault<UDynamicMeshElementSelectionUserSettings>();
	SavedSettings->OnSelectionSettingsChanged.RemoveAll(this);
	SavedSettings->OnDisplaySettingsChanged.RemoveAll(this);

	DestroyVisualizer();

	if (UDynamicMesh* TargetMesh = Mesh.Get())
	{
		TargetMesh->OnMeshChanged().Remove(MeshChangedHandle);
	}
	MeshChangedHandle.Reset();
	Mesh.Reset();

	Selectables.Reset();
	VisibilityBufferCache.Reset();
	GroupTopology.Reset();
	HoverDeviceRay.Reset();
	DragState.Reset();
	bIsShutdown = true;

	UInteractionMechanic::Shutdown();
}

void UDynamicMeshElementSelectionMechanic::Initialize(UDynamicMesh* InMesh, UWorld* InWorld, const FTransform& InLocalToWorld)
{
	check(InMesh != nullptr);

	DestroyVisualizer();
	if (UDynamicMesh* PreviousMesh = Mesh.Get())
	{
		PreviousMesh->OnMeshChanged().Remove(MeshChangedHandle);
	}

	Mesh = InMesh;
	LocalToWorld = InLocalToWorld;
	MeshChangedHandle = InMesh->OnMeshChanged().AddUObject(this, &UDynamicMeshElementSelectionMechanic::HandleMeshChanged);

	Selectables.Reset();
	VisibilityBufferCache.Reset();
	GroupTopology.Reset();
	HoverDeviceRay.Reset();
	DragState.Reset();
	ResetClickedElements();

	Selection.Reset();
	ApplySavedSettings();
	CreateVisualizer(InWorld);
	HandleSelectionReplaced();
}

void UDynamicMeshElementSelectionMechanic::NotifyMeshChanged(const FDynamicMeshChangeInfo& InChangeInfo)
{
	if (FDynamicMeshSelectables::IsSelectionSystemRelevantChange(InChangeInfo) == false)
	{
		return;
	}

	const bool bTopologyMayHaveChanged = FDynamicMeshSelectables::IsDeformationOnlyChange(InChangeInfo) == false;
	if (bTopologyMayHaveChanged)
	{
		GroupTopology.Reset();
		if (VisibilityBufferCache.IsValid())
		{
			VisibilityBufferCache->Reset();
		}
	}

	if (Selectables.IsValid())
	{
		Selectables->HandleMeshChanged(InChangeInfo);
	}

	if (bTopologyMayHaveChanged)
	{
		const bool bHadSelection = Selection.IsEmpty() == false;
		Selection.Reset();
		SelectedVertices.Reset();
		SelectedTriangles.Reset();
		ResetClickedElements();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
		if (bHadSelection)
		{
			OnSelectionChanged.Broadcast();
		}
	}
	else
	{
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover | EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
	}
}

void UDynamicMeshElementSelectionMechanic::HandleMeshChanged(UDynamicMesh* InMesh, FDynamicMeshChangeInfo InChangeInfo)
{
	NotifyMeshChanged(InChangeInfo);
}

void UDynamicMeshElementSelectionMechanic::HandleSavedSelectionSettingsChanged()
{
	if (bSavingSettings || Mesh.IsValid() == false)
	{
		return;
	}

	ApplySavedSettings();
}

void UDynamicMeshElementSelectionMechanic::HandleSavedDisplaySettingsChanged()
{
	if (Visualizer != nullptr)
	{
		Visualizer->SetStyle(GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetVisualizerStyle());
	}
}

void UDynamicMeshElementSelectionMechanic::SetLocalToWorld(const FTransform& InLocalToWorld)
{
	LocalToWorld = InLocalToWorld;
	if (Visualizer != nullptr)
	{
		Visualizer->SetLocalToWorld(LocalToWorld);
	}
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover | EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

void UDynamicMeshElementSelectionMechanic::SetMeshComponent(UPrimitiveComponent* InMeshComponent)
{
	MeshComponent = InMeshComponent;
	if (Visualizer != nullptr)
	{
		Visualizer->SetMeshComponent(InMeshComponent);
	}
}

void UDynamicMeshElementSelectionMechanic::SetEnabled(bool bInEnabled)
{
	if (bEnabled == bInEnabled)
	{
		return;
	}

	bEnabled = bInEnabled;
	if (Visualizer != nullptr)
	{
		Visualizer->SetEnabled(bEnabled);
	}

	if (bEnabled == false)
	{
		HoverDeviceRay.Reset();
		DragState.Reset();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover | EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
	}
}

void UDynamicMeshElementSelectionMechanic::InitializeSelection(const FGeometrySelection& InSelection)
{
	ApplySelection(MakeSelectionFrom(InSelection));
}

FDynamicMeshElementSelectionSettings UDynamicMeshElementSelectionMechanic::GetSettings() const
{
	FDynamicMeshElementSelectionSettings CurrentSettings;
	CurrentSettings.TopologyType = Selection.TopologyType;
	CurrentSettings.ElementType = Selection.ElementType;
	CurrentSettings.DragTool = DragTool;
	CurrentSettings.bHitBackFaces = bHitBackFaces;
	CurrentSettings.bIncludeOccluded = bIncludeOccluded;
	return CurrentSettings;
}

void UDynamicMeshElementSelectionMechanic::SetSelectionMode(EGeometryTopologyType InTopologyType, EGeometryElementType InElementType)
{
	if (Selection.TopologyType == InTopologyType && Selection.ElementType == InElementType)
	{
		return;
	}

	CommitSelection(MakeSelectionInMode(InTopologyType, InElementType), LOCTEXT("SelectionModeChange", "Change Selection Mode"));
}

void UDynamicMeshElementSelectionMechanic::SetDragTool(EDynamicMeshElementSelectionDragTool InDragTool)
{
	FDynamicMeshElementSelectionSettings NewSettings = GetSettings();
	NewSettings.DragTool = InDragTool;
	CommitSettings(NewSettings, LOCTEXT("DragToolChange", "Change Drag Tool"));
}

void UDynamicMeshElementSelectionMechanic::SetHitBackFaces(bool bInHitBackFaces)
{
	FDynamicMeshElementSelectionSettings NewSettings = GetSettings();
	NewSettings.bHitBackFaces = bInHitBackFaces;
	CommitSettings(NewSettings, LOCTEXT("HitBackFacesChange", "Change Back Face Selection"));
}

void UDynamicMeshElementSelectionMechanic::SetIncludeOccluded(bool bInIncludeOccluded)
{
	FDynamicMeshElementSelectionSettings NewSettings = GetSettings();
	NewSettings.bIncludeOccluded = bInIncludeOccluded;
	CommitSettings(NewSettings, LOCTEXT("IncludeOccludedChange", "Change Occluded Selection"));
}

void UDynamicMeshElementSelectionMechanic::ApplySettings(const FDynamicMeshElementSelectionSettings& InSettings)
{
	if (Selection.TopologyType != InSettings.TopologyType || Selection.ElementType != InSettings.ElementType)
	{
		ApplySelection(MakeSelectionInMode(InSettings.TopologyType, InSettings.ElementType));
	}

	const bool bInteractionSettingsChanged = DragTool != InSettings.DragTool
		|| bHitBackFaces != InSettings.bHitBackFaces
		|| bIncludeOccluded != InSettings.bIncludeOccluded;
	if (bInteractionSettingsChanged == false)
	{
		return;
	}

	DragTool = InSettings.DragTool;
	bHitBackFaces = InSettings.bHitBackFaces;
	bIncludeOccluded = InSettings.bIncludeOccluded;
	if (Visualizer != nullptr)
	{
		Visualizer->SetShowBackFaces(bHitBackFaces);
	}
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover | EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
	OnSettingsChanged.Broadcast();
}

void UDynamicMeshElementSelectionMechanic::ApplySavedSettings()
{
	FDynamicMeshElementSelectionSettings SavedSettings = GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetSelectionSettings();

	bool bMeshHasMultiplePolygroups = false;
	if (const UDynamicMesh* TargetMesh = Mesh.Get())
	{
		TargetMesh->ProcessMesh([&bMeshHasMultiplePolygroups](const FDynamicMesh3& InProcessedMesh)
		{
			bMeshHasMultiplePolygroups = HasMultiplePolygroups(InProcessedMesh);
		});
	}

	bTriangleFallbackForSavedPolygroupMode = SavedSettings.TopologyType == EGeometryTopologyType::Polygroup && bMeshHasMultiplePolygroups == false;
	if (bTriangleFallbackForSavedPolygroupMode)
	{
		SavedSettings.TopologyType = EGeometryTopologyType::Triangle;
	}
	ApplySettings(SavedSettings);
}

void UDynamicMeshElementSelectionMechanic::SaveSettings()
{
	UDynamicMeshElementSelectionUserSettings* SavedSettings = GetMutableDefault<UDynamicMeshElementSelectionUserSettings>();
	FDynamicMeshElementSelectionSettings SettingsToSave = GetSettings();
	if (bTriangleFallbackForSavedPolygroupMode)
	{
		SettingsToSave.TopologyType = SavedSettings->GetSelectionSettings().TopologyType;
	}

	TGuardValue<bool> SavingSettingsGuard(bSavingSettings, true);
	SavedSettings->SetSelectionSettings(SettingsToSave);
}

void UDynamicMeshElementSelectionMechanic::HandleSelectionModeChangedByUser()
{
	bTriangleFallbackForSavedPolygroupMode = false;
	SaveSettings();
}

void UDynamicMeshElementSelectionMechanic::CommitSettings(const FDynamicMeshElementSelectionSettings& InNewSettings, const FText& InTransactionName)
{
	const FDynamicMeshElementSelectionSettings CurrentSettings = GetSettings();
	if (InNewSettings == CurrentSettings)
	{
		return;
	}

	TUniquePtr<FDynamicMeshElementSelectionMechanicSettingsChange> Change = MakeUnique<FDynamicMeshElementSelectionMechanicSettingsChange>();
	Change->Before = CurrentSettings;
	Change->After = InNewSettings;
	ApplySettings(InNewSettings);
	SaveSettings();
	EmitChange(MoveTemp(Change), InTransactionName);
}

const TArray<int32>& UDynamicMeshElementSelectionMechanic::GetSelectedVertices()
{
	if (SelectedVertices.IsSet())
	{
		return SelectedVertices.GetValue();
	}

	TArray<int32>& Vertices = SelectedVertices.Emplace();
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr || Selection.IsEmpty())
	{
		return Vertices;
	}

	TSet<int32> VertexSet;
	const auto AddVertex = [&VertexSet](uint64 InVertexID, const FVector3d& InPosition)
	{
		VertexSet.Add((int32)InVertexID);
	};

	TargetMesh->ProcessMesh([this, &AddVertex](const FDynamicMesh3& InProcessedMesh)
	{
		if (Selection.TopologyType == EGeometryTopologyType::Polygroup)
		{
			EnumeratePolygroupSelectionVertices(Selection, InProcessedMesh, GetGroupTopology(), FTransform::Identity, AddVertex);
		}
		else
		{
			EnumerateTriangleSelectionVertices(Selection, InProcessedMesh, nullptr, AddVertex);
		}
	});

	Vertices = VertexSet.Array();
	return Vertices;
}

const TArray<int32>& UDynamicMeshElementSelectionMechanic::GetSelectedTriangles()
{
	if (SelectedTriangles.IsSet())
	{
		return SelectedTriangles.GetValue();
	}

	TArray<int32>& Triangles = SelectedTriangles.Emplace();
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr || Selection.IsEmpty())
	{
		return Triangles;
	}

	TSet<int32> TriangleSet;
	TargetMesh->ProcessMesh([this, &TriangleSet](const FDynamicMesh3& InProcessedMesh)
	{
		EnumerateSelectionTriangles(Selection, InProcessedMesh, [&TriangleSet](int32 InTriangleID)
		{
			TriangleSet.Add(InTriangleID);
		});
	});

	Triangles = TriangleSet.Array();
	return Triangles;
}

bool UDynamicMeshElementSelectionMechanic::GetSelectionWorldBounds(FAxisAlignedBox3d& OutWorldBounds)
{
	OutWorldBounds = FAxisAlignedBox3d::Empty();

	const UDynamicMesh* TargetMesh = Mesh.Get();
	const TArray<int32>& Vertices = GetSelectedVertices();
	if (TargetMesh == nullptr || Vertices.IsEmpty())
	{
		return false;
	}

	TargetMesh->ProcessMesh([this, &Vertices, &OutWorldBounds](const FDynamicMesh3& InProcessedMesh)
	{
		for (const int32 VertexID : Vertices)
		{
			OutWorldBounds.Contain(LocalToWorld.TransformPosition(InProcessedMesh.GetVertex(VertexID)));
		}
	});
	return true;
}

bool UDynamicMeshElementSelectionMechanic::GetSelectionWorldFrame(FFrame3d& OutWorldFrame)
{
	OutWorldFrame = FFrame3d();

	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr || Selection.IsEmpty())
	{
		return false;
	}

	if (Selection.TopologyType == EGeometryTopologyType::Polygroup)
	{
		const FGroupTopology* Topology = GetGroupTopology();
		FGroupTopologySelection TopologySelection;
		TargetMesh->ProcessMesh([this, Topology, &TopologySelection](const FDynamicMesh3& InProcessedMesh)
		{
			ConvertPolygroupSelectionToTopologySelection(Selection, InProcessedMesh, Topology, TopologySelection);
		});
		OutWorldFrame = Topology->GetSelectionFrame(TopologySelection);
	}
	else
	{
		TargetMesh->ProcessMesh([this, &OutWorldFrame](const FDynamicMesh3& InProcessedMesh)
		{
			GetTriangleSelectionFrame(Selection, InProcessedMesh, OutWorldFrame);
		});
	}

	OutWorldFrame.Transform(LocalToWorld);
	return true;
}

void UDynamicMeshElementSelectionMechanic::SetSelection(const FGeometrySelection& InSelection)
{
	CommitSelection(MakeSelectionFrom(InSelection), LOCTEXT("SetSelection", "Set Selection"));
}

void UDynamicMeshElementSelectionMechanic::ClearSelection()
{
	FGeometrySelection NewSelection;
	NewSelection.InitializeTypes(Selection);
	CommitSelection(MoveTemp(NewSelection), LOCTEXT("ClearSelection", "Clear Selection"));
}

void UDynamicMeshElementSelectionMechanic::SelectAll()
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr)
	{
		return;
	}

	FGeometrySelection NewSelection;
	NewSelection.InitializeTypes(Selection);
	const FGroupTopology* Topology = GetGroupTopologyFor(Selection);
	TargetMesh->ProcessMesh([Topology, &NewSelection](const FDynamicMesh3& InProcessedMesh)
	{
		MakeSelectAllSelection(InProcessedMesh, Topology, [](FGeoSelectionID InSelectionID) { return true; }, NewSelection);
	});

	CommitSelection(MoveTemp(NewSelection), LOCTEXT("SelectAll", "Select All"));
}

void UDynamicMeshElementSelectionMechanic::InvertSelection()
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr)
	{
		return;
	}

	FGeometrySelection NewSelection;
	const FGroupTopology* Topology = GetGroupTopologyFor(Selection);
	TargetMesh->ProcessMesh([this, Topology, &NewSelection](const FDynamicMesh3& InProcessedMesh)
	{
		MakeInvertedSelection(InProcessedMesh, Topology, Selection, NewSelection);
	});

	CommitSelection(MoveTemp(NewSelection), LOCTEXT("InvertSelection", "Invert Selection"));
}

void UDynamicMeshElementSelectionMechanic::GrowSelection()
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr || Selection.IsEmpty())
	{
		return;
	}

	FGeometrySelection NewSelection;
	const FGroupTopology* Topology = GetGroupTopologyFor(Selection);
	TargetMesh->ProcessMesh([this, Topology, &NewSelection](const FDynamicMesh3& InProcessedMesh)
	{
		MakeExpandedSelection(InProcessedMesh, Topology, Selection, NewSelection);
	});

	CommitSelection(MoveTemp(NewSelection), LOCTEXT("GrowSelection", "Grow Selection"));
}

void UDynamicMeshElementSelectionMechanic::ShrinkSelection()
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr || Selection.IsEmpty())
	{
		return;
	}

	FGeometrySelection NewSelection;
	const FGroupTopology* Topology = GetGroupTopologyFor(Selection);
	TargetMesh->ProcessMesh([this, Topology, &NewSelection](const FDynamicMesh3& InProcessedMesh)
	{
		MakeContractedSelection(InProcessedMesh, Topology, Selection, NewSelection);
	});

	CommitSelection(MoveTemp(NewSelection), LOCTEXT("ShrinkSelection", "Shrink Selection"));
}

void UDynamicMeshElementSelectionMechanic::SelectConnected()
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr || Selection.IsEmpty())
	{
		return;
	}

	FGeometrySelection NewSelection;
	NewSelection.InitializeTypes(Selection);
	const FGroupTopology* Topology = GetGroupTopologyFor(Selection);
	TargetMesh->ProcessMesh([this, Topology, &NewSelection](const FDynamicMesh3& InProcessedMesh)
	{
		MakeSelectAllConnectedSelection(InProcessedMesh, Topology, Selection,
			[](FGeoSelectionID InSelectionID) { return true; },
			[](FGeoSelectionID InSelectionIDA, FGeoSelectionID InSelectionIDB) { return true; },
			NewSelection);
	});

	CommitSelection(MoveTemp(NewSelection), LOCTEXT("SelectConnected", "Select Connected"));
}

void UDynamicMeshElementSelectionMechanic::SelectBorderVertices()
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr || Selection.IsEmpty())
	{
		return;
	}

	const FGroupTopology* Topology = GetGroupTopologyFor(Selection);
	
	const auto GetBorderIDs = [this, Topology](const FDynamicMesh3& InMesh, TSet<int32>& OutBorderIDs, TSet<int32>& OutSelectedIDs)
	{
		return Topology ?
			GetSelectionBoundaryCorners(InMesh, Topology, Selection, OutBorderIDs, OutSelectedIDs) :
			GetSelectionBoundaryVertices(InMesh, nullptr, Selection, OutBorderIDs, OutSelectedIDs);
	};
	
	const auto MakeSelectionID = [Topology](int32 InID)
	{
		return Topology ? FGeoSelectionID(Topology->GetCornerVertexID(InID), InID) : FGeoSelectionID::MeshVertex(InID);
	};

	TSet<int32> BorderIDs;
	TSet<int32> SelectedIDs;
	bool bSuccess = false;
	TargetMesh->ProcessMesh([&GetBorderIDs, &BorderIDs, &SelectedIDs, &bSuccess](const FDynamicMesh3& InProcessedMesh)
	{
		bSuccess = GetBorderIDs(InProcessedMesh, BorderIDs, SelectedIDs);
	});

	FGeometrySelection NewSelection;
	NewSelection.InitializeTypes(EGeometryElementType::Vertex, Selection.TopologyType);
	for (const int32 BorderID : BorderIDs)
	{
		NewSelection.Selection.Add(MakeSelectionID(BorderID).Encoded());
	}

	if (!bSuccess)
	{
		return;
	}

	CommitSelection(MoveTemp(NewSelection), LOCTEXT("SelectBorderVertices", "Select Border Vertices"));
}

FInputRayHit UDynamicMeshElementSelectionMechanic::IsHitByClick(const FInputDeviceRay& InClickPos)
{
	if (bEnabled == false || Mesh.IsValid() == false)
	{
		return FInputRayHit();
	}

	return FInputRayHit(TNumericLimits<float>::Max());
}

void UDynamicMeshElementSelectionMechanic::OnClicked(const FInputDeviceRay& InClickPos)
{
	if (bEnabled == false || Mesh.IsValid() == false)
	{
		return;
	}

	const EGeometrySelectionChangeType ChangeType = GetModifierChangeType();
	constexpr bool bCycleOverlapping = true;
	const TOptional<TArray<uint64>> PickedElements = PickElements(InClickPos, ChangeType, bCycleOverlapping);
	if (PickedElements.IsSet() == false)
	{
		return;
	}

	CommitQueriedElements(ChangeType, PickedElements.GetValue(), LOCTEXT("ClickSelection", "Select"));
	TrackClickedElement(PickedElements.GetValue());
}

TOptional<TArray<uint64>> UDynamicMeshElementSelectionMechanic::PickElements(const FInputDeviceRay& InClickPos, EGeometrySelectionChangeType InChangeType, bool bInCycleOverlapping)
{
	const FDynamicMeshSelectables::FSelectionMode SelectionMode(Selection);
	TOptional<FDynamicMeshSelectionVisibilityBufferCache::FPickQuery> PickQuery =
		FDynamicMeshSelectionVisibilityBufferCache::FPickQuery::Make(InClickPos, GetCurrentCameraState(), Selection, SelectionMode, GetSelectables(), InChangeType);
	if (PickQuery.IsSet() == false)
	{
		return {};
	}

	if (bInCycleOverlapping == false)
	{
		PickQuery->CycleStartSelectableIndex.Reset();
	}

	return GetVisibilityBufferCache()->QueryPick(GetSelectables().GetOrBuildModeData(SelectionMode), PickQuery.GetValue());
}

void UDynamicMeshElementSelectionMechanic::ResetClickedElements()
{
	LastClickedElement.Reset();
	PreviousClickedElement.Reset();
}

void UDynamicMeshElementSelectionMechanic::TrackClickedElement(const TArray<uint64>& InPickedElements)
{
	// An interior triangle edge is picked as both of its tri-edge IDs, which name the same edge
	TOptional<uint64> ClickedElement;
	for (const uint64 PickedElement : InPickedElements)
	{
		if (IsElementSelected(Selection, PickedElement))
		{
			ClickedElement = PickedElement;
			break;
		}
	}

	// Clicking the last clicked element again keeps the two remembered elements distinct
	if (ClickedElement.IsSet() && LastClickedElement.IsSet() && IsSameElement(Selection, ClickedElement.GetValue(), LastClickedElement.GetValue()))
	{
		return;
	}

	PreviousClickedElement = LastClickedElement;
	LastClickedElement = ClickedElement;
}

void UDynamicMeshElementSelectionMechanic::OnDoubleClicked(const FInputDeviceRay& InClickPos)
{
	if (bEnabled == false || Mesh.IsValid() == false)
	{
		return;
	}

	if (bCtrlDown)
	{
		SelectIslandAt(InClickPos, EGeometrySelectionChangeType::Remove);
	}
	else if (bShiftDown)
	{
		if (SelectLoop() == false)
		{
			SelectIslandAt(InClickPos, EGeometrySelectionChangeType::Add);
		}
	}
	else
	{
		SelectIslandAt(InClickPos, EGeometrySelectionChangeType::Replace);
	}
}

void UDynamicMeshElementSelectionMechanic::SelectIslandAt(const FInputDeviceRay& InClickPos, EGeometrySelectionChangeType InChangeType)
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	// Pick as a replace without cycling so the element under the cursor is found whether or not it is selected
	constexpr bool bCycleOverlapping = false;
	const TOptional<TArray<uint64>> PickedElements = PickElements(InClickPos, EGeometrySelectionChangeType::Replace, bCycleOverlapping);
	if (TargetMesh == nullptr || PickedElements.IsSet() == false || PickedElements->IsEmpty())
	{
		return;
	}

	FGeometrySelection ClickedSelection;
	ClickedSelection.InitializeTypes(Selection);
	ClickedSelection.Selection.Append(PickedElements.GetValue());

	FGeometrySelection IslandSelection;
	IslandSelection.InitializeTypes(Selection);
	const FGroupTopology* Topology = GetGroupTopologyFor(Selection);
	TargetMesh->ProcessMesh([Topology, &ClickedSelection, &IslandSelection](const FDynamicMesh3& InProcessedMesh)
	{
		MakeSelectAllConnectedSelection(InProcessedMesh, Topology, ClickedSelection,
			[](FGeoSelectionID InSelectionID) { return true; },
			[](FGeoSelectionID InSelectionIDA, FGeoSelectionID InSelectionIDB) { return true; },
			IslandSelection);
	});

	CommitQueriedElements(InChangeType, IslandSelection.Selection.Array(), LOCTEXT("IslandSelection", "Select Island"));
}

bool UDynamicMeshElementSelectionMechanic::SelectLoop()
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	const FGroupTopology* Topology = GetGroupTopology();
	// The first click of the double-click selected the last clicked element
	if (TargetMesh == nullptr || Topology == nullptr || LastClickedElement.IsSet() == false || PreviousClickedElement.IsSet() == false
		|| IsElementSelected(Selection, LastClickedElement.GetValue()) == false || IsElementSelected(Selection, PreviousClickedElement.GetValue()) == false)
	{
		return false;
	}

	FGeometrySelection NewSelection = Selection;
	bool bFoundLoop = false;
	TargetMesh->ProcessMesh([this, Topology, &NewSelection, &bFoundLoop](const FDynamicMesh3& InProcessedMesh)
	{
		bFoundLoop = AddElementLoopToSelection(InProcessedMesh, *Topology, PreviousClickedElement.GetValue(), LastClickedElement.GetValue(), NewSelection);
	});

	if (bFoundLoop == false)
	{
		return false;
	}

	CommitSelection(MoveTemp(NewSelection), LOCTEXT("LoopSelection", "Select Loop"));
	return true;
}

FInputRayHit UDynamicMeshElementSelectionMechanic::CanBeginClickDragSequence(const FInputDeviceRay& InPressPos)
{
	if (bEnabled == false || Mesh.IsValid() == false || DragTool == EDynamicMeshElementSelectionDragTool::None)
	{
		return FInputRayHit();
	}

	return FInputRayHit(TNumericLimits<float>::Max());
}

void UDynamicMeshElementSelectionMechanic::OnClickPress(const FInputDeviceRay& InPressPos)
{
	FDragState& NewDragState = DragState.Emplace();
	NewDragState.DragTool = DragTool;
	NewDragState.ChangeType = GetModifierChangeType();
	NewDragState.CameraState = GetCurrentCameraState();
	NewDragState.DeviceRays.Add(InPressPos);
	if (NewDragState.DragTool == EDynamicMeshElementSelectionDragTool::Path)
	{
		AddPathElements(InPressPos);
	}

	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

void UDynamicMeshElementSelectionMechanic::OnClickDrag(const FInputDeviceRay& InDragPos)
{
	if (DragState.IsSet() == false)
	{
		return;
	}

	TArray<FInputDeviceRay>& DeviceRays = DragState->DeviceRays;
	if (DragState->DragTool == EDynamicMeshElementSelectionDragTool::RectangleMarquee && DeviceRays.Num() >= 2)
	{
		DeviceRays.Last() = InDragPos;
	}
	else
	{
		DeviceRays.Add(InDragPos);
	}

	if (DragState->DragTool == EDynamicMeshElementSelectionDragTool::Path)
	{
		AddPathElements(InDragPos);
	}

	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

void UDynamicMeshElementSelectionMechanic::AddPathElements(const FInputDeviceRay& InDevicePos)
{
	const FDynamicMeshSelectables::FSelectionMode SelectionMode(Selection);
	TOptional<FDynamicMeshSelectionVisibilityBufferCache::FPickQuery> PickQuery = FDynamicMeshSelectionVisibilityBufferCache::FPickQuery::Make(
		InDevicePos, DragState->CameraState, Selection, SelectionMode, GetSelectables(), DragState->ChangeType);
	if (PickQuery.IsSet() == false)
	{
		return;
	}

	PickQuery->CycleStartSelectableIndex.Reset();
	const TArray<uint64> PickedElements = GetVisibilityBufferCache()->QueryPick(GetSelectables().GetOrBuildModeData(SelectionMode), PickQuery.GetValue());
	for (const uint64 PickedElement : PickedElements)
	{
		DragState->PathElements.AddUnique(PickedElement);
	}
}

void UDynamicMeshElementSelectionMechanic::OnClickRelease(const FInputDeviceRay& InReleasePos)
{
	OnClickDrag(InReleasePos);
	if (DragState.IsSet() == false)
	{
		return;
	}

	const FDragState FinishedDragState = MoveTemp(DragState.GetValue());
	DragState.Reset();
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);

	if (FinishedDragState.DragTool == EDynamicMeshElementSelectionDragTool::Path)
	{
		if (bEnabled && Mesh.IsValid())
		{
			CommitQueriedElements(FinishedDragState.ChangeType, FinishedDragState.PathElements, LOCTEXT("PathSelection", "Path Select"));
		}
		return;
	}

	const FDynamicMeshSelectables::FSelectionMode SelectionMode(Selection);
	if (bEnabled == false || Mesh.IsValid() == false
		|| FDynamicMeshSelectables::IsGPUSupported() == false || FDynamicMeshSelectables::IsModeSupported(SelectionMode) == false)
	{
		return;
	}

	const TOptional<FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery> MarqueeQuery = MakeDragMarqueeQuery(
		FinishedDragState.DragTool, FinishedDragState.DeviceRays, FinishedDragState.CameraState, bIncludeOccluded);
	if (MarqueeQuery.IsSet() == false)
	{
		return;
	}

	const TArray<uint64> InsideElements = GetVisibilityBufferCache()->QueryMarquee(
		GetSelectables().GetOrBuildModeData(SelectionMode), MarqueeQuery.GetValue());
	CommitQueriedElements(FinishedDragState.ChangeType, InsideElements, LOCTEXT("MarqueeSelection", "Marquee Select"));
}

void UDynamicMeshElementSelectionMechanic::OnTerminateDragSequence()
{
	DragState.Reset();
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

FInputRayHit UDynamicMeshElementSelectionMechanic::BeginHoverSequenceHitTest(const FInputDeviceRay& InPressPos)
{
	if (bEnabled == false || Mesh.IsValid() == false)
	{
		return FInputRayHit();
	}

	return FInputRayHit(TNumericLimits<float>::Max());
}

void UDynamicMeshElementSelectionMechanic::OnBeginHover(const FInputDeviceRay& InDevicePos)
{
}

bool UDynamicMeshElementSelectionMechanic::OnUpdateHover(const FInputDeviceRay& InDevicePos)
{
	if (bEnabled == false)
	{
		return false;
	}

	HoverDeviceRay = InDevicePos;
	HoverCameraState = GetCurrentCameraState();
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover);
	return true;
}

void UDynamicMeshElementSelectionMechanic::OnEndHover()
{
	HoverDeviceRay.Reset();
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover);
}

void UDynamicMeshElementSelectionMechanic::OnUpdateModifierState(int InModifierID, bool bInIsOn)
{
	if (InModifierID == ShiftModifierID)
	{
		bShiftDown = bInIsOn;
	}
	else if (InModifierID == CtrlModifierID)
	{
		bCtrlDown = bInIsOn;
	}
}

void UDynamicMeshElementSelectionMechanic::Render(IToolsContextRenderAPI* InRenderAPI)
{
	UpdateVisualizer();
}

void UDynamicMeshElementSelectionMechanic::DrawHUD(FCanvas* InCanvas, IToolsContextRenderAPI* InRenderAPI)
{
	if (InCanvas == nullptr || DragState.IsSet() == false || DragState->DeviceRays.Num() < 2)
	{
		return;
	}

	const float DPIScale = InCanvas->GetDPIScale();
	const auto DrawLine = [InCanvas, DPIScale](const FVector2D& InStart, const FVector2D& InEnd)
	{
		FCanvasLineItem LineItem(InStart / DPIScale, InEnd / DPIScale);
		LineItem.SetColor(FLinearColor::White);
		InCanvas->DrawItem(LineItem);
	};

	const TArray<FInputDeviceRay>& DeviceRays = DragState->DeviceRays;
	if (DragState->DragTool == EDynamicMeshElementSelectionDragTool::RectangleMarquee)
	{
		const FVector2D Start = DeviceRays[0].ScreenPosition;
		const FVector2D End = DeviceRays.Last().ScreenPosition;
		DrawLine(Start, FVector2D(End.X, Start.Y));
		DrawLine(FVector2D(End.X, Start.Y), End);
		DrawLine(End, FVector2D(Start.X, End.Y));
		DrawLine(FVector2D(Start.X, End.Y), Start);
		return;
	}

	const int32 NumDeviceRays = DeviceRays.Num();
	const int32 NumLines = DragState->DragTool == EDynamicMeshElementSelectionDragTool::Path ? NumDeviceRays - 1 : NumDeviceRays;
	for (int32 DeviceRayIndex = 0; DeviceRayIndex < NumLines; ++DeviceRayIndex)
	{
		DrawLine(DeviceRays[DeviceRayIndex].ScreenPosition, DeviceRays[(DeviceRayIndex + 1) % NumDeviceRays].ScreenPosition);
	}
}

FDynamicMeshSelectables& UDynamicMeshElementSelectionMechanic::GetSelectables()
{
	if (Selectables.IsValid() == false)
	{
		Selectables = MakePimpl<FDynamicMeshSelectables>(
			[WeakMesh = Mesh]() -> const FDynamicMesh3*
			{
				const UDynamicMesh* TargetMesh = WeakMesh.Get();
				return TargetMesh != nullptr ? TargetMesh->GetMeshPtr() : nullptr;
			},
			[this]() -> const FGroupTopology*
			{
				return GetGroupTopology();
			});
	}

	return *Selectables;
}

TSharedRef<FDynamicMeshSelectionVisibilityBufferCache, ESPMode::ThreadSafe> UDynamicMeshElementSelectionMechanic::GetVisibilityBufferCache()
{
	if (VisibilityBufferCache.IsValid() == false)
	{
		VisibilityBufferCache = MakeShared<FDynamicMeshSelectionVisibilityBufferCache, ESPMode::ThreadSafe>();
	}

	return VisibilityBufferCache.ToSharedRef();
}

const FGroupTopology* UDynamicMeshElementSelectionMechanic::GetGroupTopology()
{
	if (GroupTopology.IsValid() == false)
	{
		const UDynamicMesh* TargetMesh = Mesh.Get();
		if (TargetMesh == nullptr)
		{
			return nullptr;
		}

		constexpr bool bAutoBuild = true;
		GroupTopology = MakePimpl<FGroupTopology>(TargetMesh->GetMeshPtr(), bAutoBuild);
	}

	return GroupTopology.Get();
}

const FGroupTopology* UDynamicMeshElementSelectionMechanic::GetGroupTopologyFor(const FGeometrySelection& InSelection)
{
	return InSelection.TopologyType == EGeometryTopologyType::Polygroup ? GetGroupTopology() : nullptr;
}

void UDynamicMeshElementSelectionMechanic::CreateVisualizer(UWorld* InWorld)
{
	if (InWorld == nullptr || FDynamicMeshSelectables::IsGPUSupported() == false)
	{
		return;
	}

	Visualizer = NewObject<UDynamicMeshSelectionVisualizer>(this);
	GetSelectables().OnChanged().AddUObject(Visualizer.Get(), &UDynamicMeshSelectionVisualizer::HandleSelectablesChanged);
	Visualizer->Initialize(InWorld, GetVisibilityBufferCache());
	Visualizer->SetStyle(GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetVisualizerStyle());
	Visualizer->SetShowBackFaces(bHitBackFaces);
	Visualizer->SetLocalToWorld(LocalToWorld);
	Visualizer->SetMeshComponent(MeshComponent.Get());
	Visualizer->SetEnabled(bEnabled);
	Visualizer->MarkDirty(EGeometrySelectionVisualizerDirtyFlags::All);
}

void UDynamicMeshElementSelectionMechanic::DestroyVisualizer()
{
	if (Visualizer == nullptr)
	{
		return;
	}

	if (Selectables.IsValid())
	{
		Selectables->OnChanged().RemoveAll(Visualizer.Get());
	}
	Visualizer->Shutdown();
	Visualizer = nullptr;
}

void UDynamicMeshElementSelectionMechanic::MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags InFlags)
{
	if (Visualizer != nullptr)
	{
		Visualizer->MarkDirty(InFlags);
	}
}

void UDynamicMeshElementSelectionMechanic::UpdateVisualizer()
{
	if (Visualizer == nullptr || Mesh.IsValid() == false)
	{
		return;
	}

	const FDynamicMeshSelectables::FSelectionMode SelectionMode(Selection);

	if (Visualizer->IsSelectionDirty())
	{
		Visualizer->SetSelection(Selection, GetSelectables());
	}

	if (Visualizer->IsHoverDirty())
	{
		TOptional<FDynamicMeshSelectionVisibilityBufferCache::FPickQuery> PickQuery;
		if (HoverDeviceRay.IsSet())
		{
			PickQuery = FDynamicMeshSelectionVisibilityBufferCache::FPickQuery::Make(
				HoverDeviceRay.GetValue(), HoverCameraState, Selection, SelectionMode, GetSelectables(), GetModifierChangeType());
		}

		if (PickQuery.IsSet())
		{
			Visualizer->SetHover(GetVisibilityBufferCache()->MakeHoverMask(GetSelectables().GetOrBuildModeData(SelectionMode), PickQuery.GetValue()));
		}
		else
		{
			Visualizer->SetHover(nullptr);
		}
	}

	if (Visualizer->IsMarqueePreviewDirty())
	{
		FDynamicMeshSelectableBitMaskGPUPtr SelectableInRegionMask;
		EGeometrySelectionChangeType ChangeType = EGeometrySelectionChangeType::Replace;
		const bool bCanPreview = DragState.IsSet()
			&& FDynamicMeshSelectables::IsGPUSupported() && FDynamicMeshSelectables::IsModeSupported(SelectionMode);
		if (bCanPreview)
		{
			ChangeType = DragState->ChangeType;
			if (DragState->DragTool == EDynamicMeshElementSelectionDragTool::Path)
			{
				FGeometrySelection PathSelection;
				PathSelection.InitializeTypes(Selection);
				PathSelection.Selection.Append(DragState->PathElements);
				SelectableInRegionMask = GetSelectables().MakeMask(PathSelection);
			}
			else if (const TOptional<FDynamicMeshSelectionVisibilityBufferCache::FMarqueeQuery> MarqueeQuery = MakeDragMarqueeQuery(
				DragState->DragTool, DragState->DeviceRays, DragState->CameraState, bIncludeOccluded))
			{
				SelectableInRegionMask = GetVisibilityBufferCache()->MakeMarqueeMask(
					GetSelectables().GetOrBuildModeData(SelectionMode), MarqueeQuery.GetValue());
			}
		}

		Visualizer->SetMarqueePreview(MoveTemp(SelectableInRegionMask), ChangeType);
	}
}

FGeometrySelectionHitQueryConfig UDynamicMeshElementSelectionMechanic::MakeHitQueryConfig(const FGeometrySelection& InSelection) const
{
	FGeometrySelectionHitQueryConfig QueryConfig;
	QueryConfig.TopologyType = InSelection.TopologyType;
	QueryConfig.ElementType = InSelection.ElementType;
	QueryConfig.bOnlyVisible = bIncludeOccluded == false;
	QueryConfig.bHitBackFaces = bHitBackFaces;
	return QueryConfig;
}

EGeometrySelectionChangeType UDynamicMeshElementSelectionMechanic::GetModifierChangeType() const
{
	if (bShiftDown)
	{
		return EGeometrySelectionChangeType::Add;
	}

	if (bCtrlDown)
	{
		return EGeometrySelectionChangeType::Remove;
	}

	return EGeometrySelectionChangeType::Replace;
}

FViewCameraState UDynamicMeshElementSelectionMechanic::GetCurrentCameraState() const
{
	FViewCameraState CameraState;
	GetParentTool()->GetToolManager()->GetContextQueriesAPI()->GetCurrentViewState(CameraState);
	return CameraState;
}

void UDynamicMeshElementSelectionMechanic::CommitQueriedElements(
	EGeometrySelectionChangeType InChangeType, const TArray<uint64>& InElements, const FText& InTransactionName)
{
	FGeometrySelection NewSelection = Selection;
	if (InElements.IsEmpty())
	{
		if (InChangeType != EGeometrySelectionChangeType::Replace)
		{
			return;
		}
		NewSelection.Reset();
	}
	else
	{
		const bool bEnableTopologyIDFiltering =
			NewSelection.TopologyType == EGeometryTopologyType::Polygroup && NewSelection.ElementType != EGeometryElementType::Vertex;
		FGeometrySelectionEditor SelectionEditor;
		SelectionEditor.Initialize(&NewSelection, MakeHitQueryConfig(NewSelection), bEnableTopologyIDFiltering);
		UpdateSelectionWithNewElements(&SelectionEditor, InChangeType, InElements);
	}

	CommitSelection(MoveTemp(NewSelection), InTransactionName);
}

bool UDynamicMeshElementSelectionMechanic::ConvertSelectionToMode(const FGeometrySelection& InSelection, FGeometrySelection& InOutConvertedSelection)
{
	const UDynamicMesh* TargetMesh = Mesh.Get();
	if (TargetMesh == nullptr)
	{
		return false;
	}

	const bool bNeedsGroupTopology = InSelection.TopologyType == EGeometryTopologyType::Polygroup
		|| InOutConvertedSelection.TopologyType == EGeometryTopologyType::Polygroup;
	const FGroupTopology* Topology = bNeedsGroupTopology ? GetGroupTopology() : nullptr;

	bool bConverted = false;
	TargetMesh->ProcessMesh([Topology, &InSelection, &InOutConvertedSelection, &bConverted](const FDynamicMesh3& InProcessedMesh)
	{
		bConverted = ConvertSelection(InProcessedMesh, Topology, InSelection, InOutConvertedSelection, EEnumerateSelectionConversionParams::ContainSelection);
	});
	return bConverted;
}

FGeometrySelection UDynamicMeshElementSelectionMechanic::MakeSelectionInMode(EGeometryTopologyType InTopologyType, EGeometryElementType InElementType)
{
	FGeometrySelection NewSelection;
	NewSelection.InitializeTypes(InElementType, InTopologyType);
	if (Selection.IsEmpty() == false)
	{
		ConvertSelectionToMode(Selection, NewSelection);
	}
	return NewSelection;
}

FGeometrySelection UDynamicMeshElementSelectionMechanic::MakeSelectionFrom(const FGeometrySelection& InSelection)
{
	FGeometrySelection NewSelection;
	NewSelection.InitializeTypes(Selection);
	if (InSelection.IsSameType(Selection))
	{
		NewSelection.Selection = InSelection.Selection;
	}
	else if (InSelection.IsEmpty() == false)
	{
		ConvertSelectionToMode(InSelection, NewSelection);
	}
	return NewSelection;
}

void UDynamicMeshElementSelectionMechanic::CommitSelection(FGeometrySelection&& InNewSelection, const FText& InTransactionName)
{
	if (AreSelectionsIdentical(InNewSelection, Selection))
	{
		return;
	}

	TUniquePtr<FDynamicMeshElementSelectionMechanicChange> Change = MakeUnique<FDynamicMeshElementSelectionMechanicChange>();
	Change->Before = Selection;
	Change->After = InNewSelection;

	const bool bSelectionModeChanged = InNewSelection.IsSameType(Selection) == false;
	Selection = MoveTemp(InNewSelection);
	if (bSelectionModeChanged)
	{
		ResetClickedElements();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
	}
	HandleSelectionReplaced();
	if (bSelectionModeChanged)
	{
		HandleSelectionModeChangedByUser();
	}

	EmitChange(MoveTemp(Change), InTransactionName);
}

void UDynamicMeshElementSelectionMechanic::ApplySelection(const FGeometrySelection& InSelection)
{
	const bool bSelectionModeChanged = InSelection.IsSameType(Selection) == false;
	Selection = InSelection;
	if (bSelectionModeChanged)
	{
		ResetClickedElements();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
	}
	HandleSelectionReplaced();
}

void UDynamicMeshElementSelectionMechanic::HandleSelectionReplaced()
{
	SelectedVertices.Reset();
	SelectedTriangles.Reset();
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Selection | EGeometrySelectionVisualizerDirtyFlags::Hover);
	OnSelectionChanged.Broadcast();
}

void UDynamicMeshElementSelectionMechanic::EmitChange(TUniquePtr<FToolCommandChange> InChange, const FText& InTransactionName)
{
	UInteractiveToolManager* ToolManager = GetParentTool()->GetToolManager();
	ToolManager->BeginUndoTransaction(InTransactionName);
	ToolManager->EmitObjectChange(this, MoveTemp(InChange), InTransactionName);
	ToolManager->EndUndoTransaction();
}

bool FDynamicMeshElementSelectionMechanicCommandChange::HasExpired(UObject* InObject) const
{
	const UDynamicMeshElementSelectionMechanic* Mechanic = Cast<UDynamicMeshElementSelectionMechanic>(InObject);
	return Mechanic == nullptr || IsValid(Mechanic) == false || Mechanic->bIsShutdown;
}

void FDynamicMeshElementSelectionMechanicChange::Apply(UObject* InObject)
{
	if (UDynamicMeshElementSelectionMechanic* Mechanic = Cast<UDynamicMeshElementSelectionMechanic>(InObject))
	{
		const bool bSelectionModeChanged = After.IsSameType(Mechanic->Selection) == false;
		Mechanic->ApplySelection(After);
		if (bSelectionModeChanged)
		{
			Mechanic->HandleSelectionModeChangedByUser();
		}
	}
}

void FDynamicMeshElementSelectionMechanicChange::Revert(UObject* InObject)
{
	if (UDynamicMeshElementSelectionMechanic* Mechanic = Cast<UDynamicMeshElementSelectionMechanic>(InObject))
	{
		const bool bSelectionModeChanged = Before.IsSameType(Mechanic->Selection) == false;
		Mechanic->ApplySelection(Before);
		if (bSelectionModeChanged)
		{
			Mechanic->HandleSelectionModeChangedByUser();
		}
	}
}

FString FDynamicMeshElementSelectionMechanicChange::ToString() const
{
	return TEXT("FDynamicMeshElementSelectionMechanicChange");
}

void FDynamicMeshElementSelectionMechanicSettingsChange::Apply(UObject* InObject)
{
	if (UDynamicMeshElementSelectionMechanic* Mechanic = Cast<UDynamicMeshElementSelectionMechanic>(InObject))
	{
		Mechanic->ApplySettings(After);
		Mechanic->SaveSettings();
	}
}

void FDynamicMeshElementSelectionMechanicSettingsChange::Revert(UObject* InObject)
{
	if (UDynamicMeshElementSelectionMechanic* Mechanic = Cast<UDynamicMeshElementSelectionMechanic>(InObject))
	{
		Mechanic->ApplySettings(Before);
		Mechanic->SaveSettings();
	}
}

FString FDynamicMeshElementSelectionMechanicSettingsChange::ToString() const
{
	return TEXT("FDynamicMeshElementSelectionMechanicSettingsChange");
}

#undef LOCTEXT_NAMESPACE
