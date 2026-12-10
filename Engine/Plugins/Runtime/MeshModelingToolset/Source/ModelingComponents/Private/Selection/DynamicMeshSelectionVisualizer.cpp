// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshSelectionVisualizer.h"

#include "SceneViewExtension.h"
#include "Selection/DynamicMeshSelectionSceneViewExtension.h"

using namespace UE::Geometry;

namespace DynamicMeshSelectionVisualizerLocals
{

constexpr EGeometrySelectionVisualizerDirtyFlags SelectionServedFlags =
	EGeometrySelectionVisualizerDirtyFlags::Selectable
	| EGeometrySelectionVisualizerDirtyFlags::Selection
	| EGeometrySelectionVisualizerDirtyFlags::SoftSelection;

} // namespace DynamicMeshSelectionVisualizerLocals

using namespace DynamicMeshSelectionVisualizerLocals;

void UDynamicMeshSelectionVisualizer::Initialize(UWorld* InWorld, FDynamicMeshSelectionVisibilityBufferCacheRef InVisibilityBufferCache)
{
	if (InWorld == nullptr || ViewExtension.IsValid())
	{
		return;
	}

	ViewExtension = FSceneViewExtensions::NewExtension<FDynamicMeshSelectionSceneViewExtension>(InWorld);
	ViewExtension->SetVisible(IsPresented());
	ViewExtension->SetVisibilityBufferCache(MoveTemp(InVisibilityBufferCache));
}

void UDynamicMeshSelectionVisualizer::Shutdown()
{
	ViewExtension.Reset();
	CurrentSelectionMode.Reset();
	DirtyFlags = EGeometrySelectionVisualizerDirtyFlags::None;
}

void UDynamicMeshSelectionVisualizer::SetEnabled(bool bInEnabled)
{
	if (bEnabled == bInEnabled)
	{
		return;
	}

	bEnabled = bInEnabled;

	if (ViewExtension.IsValid())
	{
		ViewExtension->SetVisible(IsPresented());
	}
}

void UDynamicMeshSelectionVisualizer::SetInActiveTransformation(bool bInInActiveTransformation)
{
}

void UDynamicMeshSelectionVisualizer::MarkDirty(EGeometrySelectionVisualizerDirtyFlags InFlags)
{
	EnumAddFlags(DirtyFlags, InFlags);
}

void UDynamicMeshSelectionVisualizer::SetStyle(const FGeometrySelectionVisualizerStyle& InStyle)
{
	// Force the alpha to be 1.0 for this visualizer, can relax this in the future if needed
	FGeometrySelectionVisualizerStyle Style = InStyle;
	Style.Unselected.A = 1.0f;
	Style.Selected.A = 1.0f;
	Style.HoverOverSelected.A = 1.0f;
	Style.HoverOverUnselected.A = 1.0f;
	Style.SoftSelected.A = 1.0f;

	if (ViewExtension.IsValid())
	{
		ViewExtension->SetStyle(Style);
	}
}

void UDynamicMeshSelectionVisualizer::SetShowBackFaces(bool bInShowBackFaces)
{
	if (ViewExtension.IsValid())
	{
		ViewExtension->SetShowBackFaces(bInShowBackFaces);
	}
}

void UDynamicMeshSelectionVisualizer::HandleSelectablesChanged(
	const FDynamicMeshChangeInfo& InChangeInfo, FDynamicMeshSelectables& InOutSelectables)
{
	if (FDynamicMeshSelectables::IsDeformationOnlyChange(InChangeInfo))
	{
		return;
	}

	if (CurrentSelectionMode.IsSet())
	{
		SetSelectable(CurrentSelectionMode.GetValue(), InOutSelectables);
	}
}

bool UDynamicMeshSelectionVisualizer::IsSelectionDirty() const
{
	return IsPresented() && EnumHasAnyFlags(DirtyFlags, SelectionServedFlags);
}

bool UDynamicMeshSelectionVisualizer::IsHoverDirty() const
{
	return IsPresented() && EnumHasAnyFlags(DirtyFlags, EGeometrySelectionVisualizerDirtyFlags::Hover);
}

bool UDynamicMeshSelectionVisualizer::IsMarqueePreviewDirty() const
{
	return IsPresented() && EnumHasAnyFlags(DirtyFlags, EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

void UDynamicMeshSelectionVisualizer::SetLocalToWorld(const FTransform& InLocalToWorld)
{
	if (ViewExtension.IsValid())
	{
		ViewExtension->SetLocalToWorld(InLocalToWorld);
	}
}

void UDynamicMeshSelectionVisualizer::SetMeshComponent(const UPrimitiveComponent* InMeshComponent)
{
	if (ViewExtension.IsValid())
	{
		ViewExtension->SetMeshComponent(InMeshComponent);
	}
}

void UDynamicMeshSelectionVisualizer::SetSelection(
	const FGeometrySelection& InSelection, FDynamicMeshSelectables& InOutSelectables)
{
	const FDynamicMeshSelectables::FSelectionMode SelectionMode(InSelection);
	CurrentSelectionMode = SelectionMode;

	const bool bSelectableChanged = EnumHasAnyFlags(DirtyFlags, EGeometrySelectionVisualizerDirtyFlags::Selectable);
	if (bSelectableChanged)
	{
		SetSelectable(SelectionMode, InOutSelectables);
	}

	const bool bSelectionChanged = bSelectableChanged || EnumHasAnyFlags(DirtyFlags,
		EGeometrySelectionVisualizerDirtyFlags::Selection | EGeometrySelectionVisualizerDirtyFlags::SoftSelection);
	if (bSelectionChanged && ViewExtension.IsValid())
	{
		FDynamicMeshSelectableBitMaskGPUPtr SelectionMask;
		FDynamicMeshSelectableSoftWeightsGPUPtr SoftWeights;
		if (FDynamicMeshSelectables::IsModeSupported(SelectionMode))
		{
			SelectionMask = InOutSelectables.MakeMask(InSelection);
			if (InSelection.SoftSelectedVertices.IsEmpty() == false)
			{
				SoftWeights = InOutSelectables.MakeSoftWeights(InSelection);
			}
		}

		ViewExtension->SetSelection(MoveTemp(SelectionMask), MoveTemp(SoftWeights));
	}

	EnumRemoveFlags(DirtyFlags, SelectionServedFlags);
}

void UDynamicMeshSelectionVisualizer::SetHover(FDynamicMeshSelectableBitMaskGPUPtr InHoverMask)
{
	if (ViewExtension.IsValid())
	{
		ViewExtension->SetHover(MoveTemp(InHoverMask));
	}

	EnumRemoveFlags(DirtyFlags, EGeometrySelectionVisualizerDirtyFlags::Hover);
}

void UDynamicMeshSelectionVisualizer::SetMarqueePreview(
	FDynamicMeshSelectableBitMaskGPUPtr InSelectableInRegionMask, EGeometrySelectionChangeType InChangeType)
{
	if (ViewExtension.IsValid())
	{
		ViewExtension->SetMarqueePreview(MoveTemp(InSelectableInRegionMask), InChangeType);
	}

	EnumRemoveFlags(DirtyFlags, EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

void UDynamicMeshSelectionVisualizer::SetSelectable(
	const FDynamicMeshSelectables::FSelectionMode& InMode, FDynamicMeshSelectables& InOutSelectables)
{
	if (ViewExtension.IsValid() == false)
	{
		return;
	}

	FDynamicMeshSelectableModeData::FRenderDataPtr ModeRenderData;
	if (FDynamicMeshSelectables::IsModeSupported(InMode))
	{
		ModeRenderData = InOutSelectables.GetOrBuildModeData(InMode).RenderData;
	}

	ViewExtension->SetSelectable(InMode, MoveTemp(ModeRenderData));
}
