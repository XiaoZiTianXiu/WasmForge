// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "BoxTypes.h"
#include "FrameTypes.h"
#include "InputState.h"
#include "InteractionMechanic.h"
#include "InteractiveToolChange.h"
#include "Selection/GeometrySelectionVisualizer.h"
#include "Selections/GeometrySelection.h"
#include "Templates/PimplPtr.h"
#include "Templates/SharedPointer.h"
#include "ToolContextInterfaces.h"

#include "DynamicMeshElementSelectionMechanic.generated.h"

#define UE_API MODELINGCOMPONENTS_API

class FCanvas;
class UDynamicMesh;
class UDynamicMeshSelectionVisualizer;
class ULocalDoubleClickInputBehavior;
class UMouseHoverBehavior;
class UPrimitiveComponent;
class USingleClickOrDragInputBehavior;
struct FDynamicMeshChangeInfo;

namespace UE::Geometry
{
	class FDynamicMeshSelectables;
	class FDynamicMeshSelectionVisibilityBufferCache;
	class FGroupTopology;
}

UENUM()
enum class UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") EDynamicMeshElementSelectionDragTool : uint8
{
	None,
	RectangleMarquee,
	PolyLassoMarquee,
	Path
};

struct UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") FDynamicMeshElementSelectionSettings
{
	UE::Geometry::EGeometryTopologyType TopologyType = UE::Geometry::EGeometryTopologyType::Triangle;
	UE::Geometry::EGeometryElementType ElementType = UE::Geometry::EGeometryElementType::Vertex;
	EDynamicMeshElementSelectionDragTool DragTool = EDynamicMeshElementSelectionDragTool::RectangleMarquee;
	bool bHitBackFaces = true;
	bool bIncludeOccluded = false;

	bool operator==(const FDynamicMeshElementSelectionSettings& InOther) const = default;
};

UCLASS(MinimalAPI, Transient)
class UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") UDynamicMeshElementSelectionMechanic
	: public UInteractionMechanic
	, public IClickBehaviorTarget
	, public IClickDragBehaviorTarget
	, public IHoverBehaviorTarget
{
	GENERATED_BODY()

	friend class FDynamicMeshElementSelectionMechanicCommandChange;
	friend class FDynamicMeshElementSelectionMechanicChange;
	friend class FDynamicMeshElementSelectionMechanicSettingsChange;

public:
	UE_API UDynamicMeshElementSelectionMechanic();
	UE_API virtual ~UDynamicMeshElementSelectionMechanic();

	UE_API virtual void Setup(UInteractiveTool* InParentTool) override;
	UE_API virtual void Shutdown() override;
	UE_API virtual void Render(IToolsContextRenderAPI* InRenderAPI) override;
	UE_API void DrawHUD(FCanvas* InCanvas, IToolsContextRenderAPI* InRenderAPI);

	/** Select on InMesh, placed in InWorld by InLocalToWorld. Clears the selection and applies the saved selection settings without recording an undo step. */
	UE_API void Initialize(UDynamicMesh* InMesh, UWorld* InWorld, const FTransform& InLocalToWorld);

	/** Replace the selection without recording an undo step. InSelection is converted if its type differs from the selection mode. */
	UE_API void InitializeSelection(const UE::Geometry::FGeometrySelection& InSelection);

	/** Handle a mesh change that was not broadcast through UDynamicMesh::OnMeshChanged. */
	UE_API void NotifyMeshChanged(const FDynamicMeshChangeInfo& InChangeInfo);

	UE_API void SetLocalToWorld(const FTransform& InLocalToWorld);
	const FTransform& GetLocalToWorld() const { return LocalToWorld; }

	/**
	 * Set the component that renders the selected mesh. In wireframe view modes it is hidden while the overlay is shown,
	 * since the overlay already draws the mesh edges. Picking does not use the component.
	 */
	UE_API void SetMeshComponent(UPrimitiveComponent* InMeshComponent);

	/** Enables input, the overlay and picking together. */
	UE_API void SetEnabled(bool bInEnabled);
	bool IsEnabled() const { return bEnabled; }

	UE_API FDynamicMeshElementSelectionSettings GetSettings() const;

	/** Switch the selection mode, converting the current selection, as a single undo step. The new mode is saved for all mechanics. */
	UE_API void SetSelectionMode(UE::Geometry::EGeometryTopologyType InTopologyType, UE::Geometry::EGeometryElementType InElementType);
	UE::Geometry::EGeometryTopologyType GetTopologyType() const { return Selection.TopologyType; }
	UE::Geometry::EGeometryElementType GetElementType() const { return Selection.ElementType; }

	UE_API void SetDragTool(EDynamicMeshElementSelectionDragTool InDragTool);
	EDynamicMeshElementSelectionDragTool GetDragTool() const { return DragTool; }

	UE_API void SetHitBackFaces(bool bInHitBackFaces);
	bool GetHitBackFaces() const { return bHitBackFaces; }

	UE_API void SetIncludeOccluded(bool bInIncludeOccluded);
	bool GetIncludeOccluded() const { return bIncludeOccluded; }

	const UE::Geometry::FGeometrySelection& GetSelection() const { return Selection; }
	bool HasSelection() const { return Selection.IsEmpty() == false; }

	/** @return the mesh vertices touched by the selection, cached until the selection or mesh topology changes */
	UE_API const TArray<int32>& GetSelectedVertices();

	/** @return the mesh triangles touched by the selection, cached until the selection or mesh topology changes */
	UE_API const TArray<int32>& GetSelectedTriangles();

	/** @return false if nothing is selected */
	UE_API bool GetSelectionWorldBounds(UE::Geometry::FAxisAlignedBox3d& OutWorldBounds);

	/** @return false if nothing is selected */
	UE_API bool GetSelectionWorldFrame(UE::Geometry::FFrame3d& OutWorldFrame);

	/** Replace the selection as a single undo step. InSelection is converted if its type differs from the selection mode. */
	UE_API void SetSelection(const UE::Geometry::FGeometrySelection& InSelection);
	UE_API void ClearSelection();
	UE_API void SelectAll();
	UE_API void InvertSelection();
	UE_API void GrowSelection();
	UE_API void ShrinkSelection();
	UE_API void SelectConnected();

	/** Replace the selection with the mesh vertices on its border, switching to triangle vertex selection. */
	UE_API void SelectBorderVertices();

	/** Broadcast once per selection or selection mode change, including undo and redo. */
	FSimpleMulticastDelegate OnSelectionChanged;

	/** Broadcast once per drag tool, back face or occlusion setting change, including undo and redo. */
	FSimpleMulticastDelegate OnSettingsChanged;

	//~ IClickBehaviorTarget
	UE_API virtual FInputRayHit IsHitByClick(const FInputDeviceRay& InClickPos) override;
	UE_API virtual void OnClicked(const FInputDeviceRay& InClickPos) override;

	//~ IClickDragBehaviorTarget
	UE_API virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& InPressPos) override;
	UE_API virtual void OnClickPress(const FInputDeviceRay& InPressPos) override;
	UE_API virtual void OnClickDrag(const FInputDeviceRay& InDragPos) override;
	UE_API virtual void OnClickRelease(const FInputDeviceRay& InReleasePos) override;
	UE_API virtual void OnTerminateDragSequence() override;

	//~ IHoverBehaviorTarget
	UE_API virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay& InPressPos) override;
	UE_API virtual void OnBeginHover(const FInputDeviceRay& InDevicePos) override;
	UE_API virtual bool OnUpdateHover(const FInputDeviceRay& InDevicePos) override;
	UE_API virtual void OnEndHover() override;

	//~ IModifierToggleBehaviorTarget
	UE_API virtual void OnUpdateModifierState(int InModifierID, bool bInIsOn) override;

private:
	struct FDragState
	{
		EDynamicMeshElementSelectionDragTool DragTool = EDynamicMeshElementSelectionDragTool::None;
		UE::Geometry::EGeometrySelectionChangeType ChangeType = UE::Geometry::EGeometrySelectionChangeType::Replace;
		FViewCameraState CameraState;
		TArray<FInputDeviceRay> DeviceRays;
		TArray<uint64> PathElements;
	};

	void HandleMeshChanged(UDynamicMesh* InMesh, FDynamicMeshChangeInfo InChangeInfo);
	void HandleSavedSelectionSettingsChanged();
	void HandleSavedDisplaySettingsChanged();

	UE::Geometry::FDynamicMeshSelectables& GetSelectables();
	TSharedRef<UE::Geometry::FDynamicMeshSelectionVisibilityBufferCache, ESPMode::ThreadSafe> GetVisibilityBufferCache();
	const UE::Geometry::FGroupTopology* GetGroupTopology();
	const UE::Geometry::FGroupTopology* GetGroupTopologyFor(const UE::Geometry::FGeometrySelection& InSelection);

	void CreateVisualizer(UWorld* InWorld);
	void DestroyVisualizer();
	void MarkVisualizerDirty(UE::Geometry::EGeometrySelectionVisualizerDirtyFlags InFlags);
	void UpdateVisualizer();

	UE::Geometry::FGeometrySelectionHitQueryConfig MakeHitQueryConfig(const UE::Geometry::FGeometrySelection& InSelection) const;
	UE::Geometry::EGeometrySelectionChangeType GetModifierChangeType() const;
	FViewCameraState GetCurrentCameraState() const;
	/** @param bInCycleOverlapping pick the next of several overlapping elements when the only selected element is under the cursor */
	TOptional<TArray<uint64>> PickElements(const FInputDeviceRay& InClickPos, UE::Geometry::EGeometrySelectionChangeType InChangeType, bool bInCycleOverlapping);
	void AddPathElements(const FInputDeviceRay& InDevicePos);
	void ResetClickedElements();
	void TrackClickedElement(const TArray<uint64>& InPickedElements);
	void OnDoubleClicked(const FInputDeviceRay& InClickPos);
	/** Apply the island of the element under the cursor to the selection with InChangeType */
	void SelectIslandAt(const FInputDeviceRay& InClickPos, UE::Geometry::EGeometrySelectionChangeType InChangeType);
	/** @return false if the last two clicked elements are not both selected or no loop runs through them */
	bool SelectLoop();

	void ApplySettings(const FDynamicMeshElementSelectionSettings& InSettings);
	void ApplySavedSettings();
	void SaveSettings();
	void HandleSelectionModeChangedByUser();
	void CommitSettings(const FDynamicMeshElementSelectionSettings& InNewSettings, const FText& InTransactionName);
	void CommitQueriedElements(
		UE::Geometry::EGeometrySelectionChangeType InChangeType, const TArray<uint64>& InElements, const FText& InTransactionName);
	bool ConvertSelectionToMode(const UE::Geometry::FGeometrySelection& InSelection, UE::Geometry::FGeometrySelection& InOutConvertedSelection);
	UE::Geometry::FGeometrySelection MakeSelectionInMode(UE::Geometry::EGeometryTopologyType InTopologyType, UE::Geometry::EGeometryElementType InElementType);
	UE::Geometry::FGeometrySelection MakeSelectionFrom(const UE::Geometry::FGeometrySelection& InSelection);
	void CommitSelection(UE::Geometry::FGeometrySelection&& InNewSelection, const FText& InTransactionName);
	void ApplySelection(const UE::Geometry::FGeometrySelection& InSelection);
	void HandleSelectionReplaced();
	void EmitChange(TUniquePtr<FToolCommandChange> InChange, const FText& InTransactionName);

	UPROPERTY()
	TObjectPtr<USingleClickOrDragInputBehavior> ClickOrDragBehavior;

	UPROPERTY()
	TObjectPtr<UMouseHoverBehavior> HoverBehavior;

	UPROPERTY()
	TObjectPtr<ULocalDoubleClickInputBehavior> DoubleClickBehavior;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSelectionVisualizer> Visualizer;

	TWeakObjectPtr<UDynamicMesh> Mesh;
	TWeakObjectPtr<UPrimitiveComponent> MeshComponent;
	FDelegateHandle MeshChangedHandle;
	FTransform LocalToWorld = FTransform::Identity;

	TPimplPtr<UE::Geometry::FDynamicMeshSelectables> Selectables;
	TSharedPtr<UE::Geometry::FDynamicMeshSelectionVisibilityBufferCache, ESPMode::ThreadSafe> VisibilityBufferCache;
	TPimplPtr<UE::Geometry::FGroupTopology> GroupTopology;

	UE::Geometry::FGeometrySelection Selection;
	TOptional<TArray<int32>> SelectedVertices;
	TOptional<TArray<int32>> SelectedTriangles;

	EDynamicMeshElementSelectionDragTool DragTool = EDynamicMeshElementSelectionDragTool::RectangleMarquee;
	bool bEnabled = true;
	bool bHitBackFaces = true;
	bool bIncludeOccluded = false;
	bool bTriangleFallbackForSavedPolygroupMode = false;
	bool bSavingSettings = false;
	bool bShiftDown = false;
	bool bCtrlDown = false;
	bool bIsShutdown = false;

	TOptional<FInputDeviceRay> HoverDeviceRay;
	FViewCameraState HoverCameraState;
	TOptional<FDragState> DragState;

	// Last two distinct elements selected by clicks, which a loop selection runs between
	TOptional<uint64> LastClickedElement;
	TOptional<uint64> PreviousClickedElement;
};

class UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") FDynamicMeshElementSelectionMechanicCommandChange : public FToolCommandChange
{
public:
	UE_API virtual bool HasExpired(UObject* InObject) const override;
};

class UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") FDynamicMeshElementSelectionMechanicChange : public FDynamicMeshElementSelectionMechanicCommandChange
{
public:
	UE::Geometry::FGeometrySelection Before;
	UE::Geometry::FGeometrySelection After;

	UE_API virtual void Apply(UObject* InObject) override;
	UE_API virtual void Revert(UObject* InObject) override;
	UE_API virtual FString ToString() const override;
};

class UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") FDynamicMeshElementSelectionMechanicSettingsChange : public FDynamicMeshElementSelectionMechanicCommandChange
{
public:
	FDynamicMeshElementSelectionSettings Before;
	FDynamicMeshElementSelectionSettings After;

	UE_API virtual void Apply(UObject* InObject) override;
	UE_API virtual void Revert(UObject* InObject) override;
	UE_API virtual FString ToString() const override;
};

#undef UE_API
