// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewportInteractions/SKMModelingToolsGeometryRectangleMarqueeSelection.h"

#include "InteractiveToolManager.h"
#include "InteractiveToolsContext.h"
#include "Selection/GeometrySelectionManager.h"
#include "ViewportInteractions/ViewportInteractionsBehaviorSource.h"

namespace SKMModelingToolsGeometryRectangleMarqueeSelectionLocals
{

[[nodiscard]] static bool CanUpdateSelection(const TWeakObjectPtr<UGeometrySelectionManager>& InSelectionManager)
{
	return InSelectionManager.IsValid()
		&& InSelectionManager->HasActiveTargets()
		&& InSelectionManager->GetMeshTopologyMode() != UGeometrySelectionManager::EMeshTopologyMode::None;
}

[[nodiscard]] static UE::Geometry::FGeometrySelectionUpdateConfig MakeUpdateConfig(const FInputDeviceState& InInputState)
{
	UE::Geometry::FGeometrySelectionUpdateConfig UpdateConfig;
	UpdateConfig.ChangeType = UE::Geometry::EGeometrySelectionChangeType::Replace;
	if (FInputDeviceState::IsShiftKeyDown(InInputState))
	{
		UpdateConfig.ChangeType = UE::Geometry::EGeometrySelectionChangeType::Add;
	}
	else if (FInputDeviceState::IsCtrlKeyDown(InInputState))
	{
		UpdateConfig.ChangeType = UE::Geometry::EGeometrySelectionChangeType::Remove;
	}
	return UpdateConfig;
}

} // namespace SKMModelingToolsGeometryRectangleMarqueeSelectionLocals

USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection::USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection()
{
	InteractionName = TEXT("Skeletal Mesh Modeling Tools Geometry Rectangle Marquee Selection");
	Groups = { UE::Editor::ViewportInteractions::BoxSelect, UE::Editor::ViewportInteractions::FrustumSelect };

	if (UViewportClickDragBehavior* ClickDragBehavior = ClickDragInputBehavior.Get())
	{
		using namespace UE::Editor::ViewportInteractions;
		ClickDragBehavior->SetBindings({
			FButtonBinding(EKeys::LeftMouseButton).TriggersStart(),
			FButtonBinding(EKeys::LeftControl).Required(false),
			FButtonBinding(EKeys::LeftShift).Required(false)
		});
	}
}

void USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection::BindSelectionManager(UGeometrySelectionManager* InSelectionManager)
{
	SelectionManager = InSelectionManager;
}

FInputRayHit USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	if (IsEnabled())
	{
		return FInputRayHit(TNumericLimits<float>::Max());
	}

	return FInputRayHit(); 
}

void USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection::OnDragStart(const FInputDeviceRay& InPressPos)
{
	if (UViewportInteractionsBehaviorSource* BehaviorSource = GetViewportInteractionsBehaviorSource())
	{
		BehaviorSource->SetMouseCursorOverride(EMouseCursor::Default);
	}

	bIsDragging = true;
	OnActivateTool().Broadcast();

	const FVector2D MouseDownPosition = ClickDragInputBehavior->GetMouseDownRay().ScreenPosition;
	Start = FVector(MouseDownPosition.X, MouseDownPosition.Y, 0);
	End = Start;
}

void USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection::OnDrag(const FDragArgs& InDrag)
{
	End = FVector(InDrag.Ray.ScreenPosition.X, InDrag.Ray.ScreenPosition.Y, 0);

	if (SKMModelingToolsGeometryRectangleMarqueeSelectionLocals::CanUpdateSelection(SelectionManager))
	{
		IGeometrySelector::FRectangleMarqueeQueryInfo RectangleMarqueeInfo;
		RectangleMarqueeInfo.StartDeviceRay = ClickDragInputBehavior->GetMouseDownRay();
		RectangleMarqueeInfo.EndDeviceRay = InDrag.Ray;
		SelectionManager->GetToolsContext()->ToolManager->GetContextQueriesAPI()->GetCurrentViewState(RectangleMarqueeInfo.CameraState);

		SelectionManager->UpdateSelectionPreviewViaRectangleMarquee(RectangleMarqueeInfo, SKMModelingToolsGeometryRectangleMarqueeSelectionLocals::MakeUpdateConfig(InputState));
	}
}

void USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection::OnDragEnd(const FInputDeviceRay& InReleasePos)
{
	End = FVector(InReleasePos.ScreenPosition.X, InReleasePos.ScreenPosition.Y, 0);

	if (SKMModelingToolsGeometryRectangleMarqueeSelectionLocals::CanUpdateSelection(SelectionManager))
	{
		const UE::Geometry::FGeometrySelectionUpdateConfig UpdateConfig = SKMModelingToolsGeometryRectangleMarqueeSelectionLocals::MakeUpdateConfig(InputState);

		IGeometrySelector::FRectangleMarqueeQueryInfo RectangleMarqueeInfo;
		RectangleMarqueeInfo.StartDeviceRay = ClickDragInputBehavior->GetMouseDownRay();
		RectangleMarqueeInfo.EndDeviceRay = InReleasePos;
		SelectionManager->GetToolsContext()->ToolManager->GetContextQueriesAPI()->GetCurrentViewState(RectangleMarqueeInfo.CameraState);

		UE::Geometry::FGeometrySelectionUpdateResult Result;
		SelectionManager->UpdateSelectionViaRectangleMarquee(
			RectangleMarqueeInfo, UpdateConfig, Result);
	}

	if (SelectionManager.IsValid())
	{
		SelectionManager->ClearMarqueeSelectionPreview();
	}

	UDragToolInteraction::OnDragEnd(InReleasePos);
}

