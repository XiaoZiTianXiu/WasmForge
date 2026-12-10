// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewportInteractions/SKMModelingToolsGeometryPolyLassoMarqueeSelection.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "InteractiveToolManager.h"
#include "InteractiveToolsContext.h"
#include "Selection/GeometrySelectionManager.h"
#include "ViewportInteractions/ViewportInteractionsBehaviorSource.h"

namespace SKMModelingToolsGeometryPolyLassoMarqueeSelectionLocals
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

} // namespace SKMModelingToolsGeometryPolyLassoMarqueeSelectionLocals

USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection::USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection()
{
	InteractionName = TEXT("Skeletal Mesh Modeling Tools Geometry Poly Lasso Marquee Selection");
	Groups = { UE::Editor::ViewportInteractions::BoxSelect, UE::Editor::ViewportInteractions::FrustumSelect };

	const FName UniqueName = MakeUniqueObjectName(GetTransientPackageAsObject(), UViewportClickDragBehavior::StaticClass(), *FString::Printf(TEXT("%s_Behavior"), *GetClass()->GetName()));
	UViewportClickDragBehavior* ClickDragBehavior = NewObject<UViewportClickDragBehavior>(GetTransientPackageAsObject(), UniqueName);
	ClickDragBehavior->Initialize(this);

	using namespace UE::Editor::ViewportInteractions;
	ClickDragBehavior->SetBindings({
		FButtonBinding(EKeys::LeftMouseButton).TriggersStart(),
		FButtonBinding(EKeys::LeftControl).Required(false),
		FButtonBinding(EKeys::LeftShift).Required(false)
	});

	ClickDragInputBehavior = ClickDragBehavior;

	RegisterInputBehavior(ClickDragBehavior);
}

void USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection::BindSelectionManager(UGeometrySelectionManager* InSelectionManager)
{
	SelectionManager = InSelectionManager;
}

void USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection::Draw(FCanvas* InCanvas, IToolsContextRenderAPI* InRenderAPI)
{
	if (!ensure(InRenderAPI) || !ensure(InCanvas))
	{
		return;
	}

	if (!ShouldDraw(InRenderAPI->GetViewInteractionState()) || DeviceRays.Num() < 2)
	{
		return;
	}

	const float DPIScale = InCanvas->GetDPIScale();
	const int32 NumDeviceRays = DeviceRays.Num();
	for (int32 DeviceRayIndex = 0; DeviceRayIndex < NumDeviceRays; ++DeviceRayIndex)
	{
		const FVector2D LineStart = DeviceRays[DeviceRayIndex].ScreenPosition / DPIScale;
		const FVector2D LineEnd = DeviceRays[(DeviceRayIndex + 1) % NumDeviceRays].ScreenPosition / DPIScale;
		FCanvasLineItem LineItem(LineStart, LineEnd);
		LineItem.SetColor(FLinearColor::White);
		InCanvas->DrawItem(LineItem);
	}
}

FInputRayHit USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection::CanBeginClickDragSequence(const FInputDeviceRay& InPressPos)
{
	if (IsEnabled())
	{
		return FInputRayHit(TNumericLimits<float>::Max());
	}

	return FInputRayHit();
}

void USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection::OnDragStart(const FInputDeviceRay& InPressPos)
{
	if (UViewportInteractionsBehaviorSource* BehaviorSource = GetViewportInteractionsBehaviorSource())
	{
		BehaviorSource->SetMouseCursorOverride(EMouseCursor::Default);
	}

	bIsDragging = true;
	OnActivateTool().Broadcast();

	DeviceRays.Reset();
	DeviceRays.Add(ClickDragInputBehavior->GetMouseDownRay());
	DeviceRays.Add(InPressPos);
}

void USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection::OnDrag(const FDragArgs& InDrag)
{
	DeviceRays.Add(InDrag.Ray);

	if (SKMModelingToolsGeometryPolyLassoMarqueeSelectionLocals::CanUpdateSelection(SelectionManager))
	{
		IGeometrySelector::FPolyLassoMarqueeQueryInfo PolyLassoMarqueeInfo;
		PolyLassoMarqueeInfo.DeviceRays = DeviceRays;
		SelectionManager->GetToolsContext()->ToolManager->GetContextQueriesAPI()->GetCurrentViewState(PolyLassoMarqueeInfo.CameraState);

		SelectionManager->UpdateSelectionPreviewViaPolyLassoMarquee(PolyLassoMarqueeInfo, SKMModelingToolsGeometryPolyLassoMarqueeSelectionLocals::MakeUpdateConfig(InputState));
	}
}

void USkeletalMeshModelingToolsGeometryPolyLassoMarqueeSelection::OnDragEnd(const FInputDeviceRay& InReleasePos)
{
	if (SKMModelingToolsGeometryPolyLassoMarqueeSelectionLocals::CanUpdateSelection(SelectionManager))
	{
		const UE::Geometry::FGeometrySelectionUpdateConfig UpdateConfig = SKMModelingToolsGeometryPolyLassoMarqueeSelectionLocals::MakeUpdateConfig(InputState);

		IGeometrySelector::FPolyLassoMarqueeQueryInfo PolyLassoMarqueeInfo;
		PolyLassoMarqueeInfo.DeviceRays = MoveTemp(DeviceRays);
		SelectionManager->GetToolsContext()->ToolManager->GetContextQueriesAPI()->GetCurrentViewState(PolyLassoMarqueeInfo.CameraState);

		UE::Geometry::FGeometrySelectionUpdateResult Result;
		SelectionManager->UpdateSelectionViaPolyLassoMarquee(
			PolyLassoMarqueeInfo, UpdateConfig, Result);
	}

	DeviceRays.Reset();

	if (SelectionManager.IsValid())
	{
		SelectionManager->ClearMarqueeSelectionPreview();
	}

	UDragToolInteraction::OnDragEnd(InReleasePos);
}
