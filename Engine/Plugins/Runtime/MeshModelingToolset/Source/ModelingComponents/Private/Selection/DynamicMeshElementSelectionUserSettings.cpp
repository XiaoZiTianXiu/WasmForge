// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshElementSelectionUserSettings.h"

#include "Selection/DynamicMeshSelectableOverlayPass.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DynamicMeshElementSelectionUserSettings)

#define LOCTEXT_NAMESPACE "UDynamicMeshElementSelectionUserSettings"

using namespace UE::Geometry;

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

namespace DynamicMeshElementSelectionUserSettingsLocals
{

[[nodiscard]] static EGeometryTopologyType ToTopologyType(int32 InValue)
{
	return InValue == static_cast<int32>(EGeometryTopologyType::Polygroup) ? EGeometryTopologyType::Polygroup : EGeometryTopologyType::Triangle;
}

[[nodiscard]] static EGeometryElementType ToElementType(int32 InValue)
{
	if (InValue == static_cast<int32>(EGeometryElementType::Edge))
	{
		return EGeometryElementType::Edge;
	}
	if (InValue == static_cast<int32>(EGeometryElementType::Face))
	{
		return EGeometryElementType::Face;
	}
	return EGeometryElementType::Vertex;
}

[[nodiscard]] static EDynamicMeshElementSelectionDragTool ToDragTool(int32 InValue)
{
	switch (InValue)
	{
	case static_cast<int32>(EDynamicMeshElementSelectionDragTool::None):
		return EDynamicMeshElementSelectionDragTool::None;
	case static_cast<int32>(EDynamicMeshElementSelectionDragTool::PolyLassoMarquee):
		return EDynamicMeshElementSelectionDragTool::PolyLassoMarquee;
	case static_cast<int32>(EDynamicMeshElementSelectionDragTool::Path):
		return EDynamicMeshElementSelectionDragTool::Path;
	default:
		return EDynamicMeshElementSelectionDragTool::RectangleMarquee;
	}
}

} // namespace DynamicMeshElementSelectionUserSettingsLocals

#if WITH_EDITOR
FText UDynamicMeshElementSelectionUserSettings::GetSectionText() const
{
	return LOCTEXT("SectionText", "Mesh Element Selection");
}

FText UDynamicMeshElementSelectionUserSettings::GetSectionDescription() const
{
	return LOCTEXT("SectionDescription", "Selection and display settings for mesh element selection in modeling tools.");
}
#endif

void UDynamicMeshElementSelectionUserSettings::PostInitProperties()
{
	Super::PostInitProperties();

	if (HasAnyFlags(RF_ClassDefaultObject) && IsInGameThread())
	{
		SetDynamicMeshSelectableDisplaySettings(PointSize, LineWidth, OccludedBrightness);
	}
}

#if WITH_EDITOR
void UDynamicMeshElementSelectionUserSettings::PostEditChangeProperty(FPropertyChangedEvent& InPropertyChangedEvent)
{
	Super::PostEditChangeProperty(InPropertyChangedEvent);

	ApplyDisplaySettings();
}
#endif

FGeometrySelectionVisualizerStyle UDynamicMeshElementSelectionUserSettings::GetVisualizerStyle() const
{
	FGeometrySelectionVisualizerStyle Style;
	Style.Unselected = UnselectedColor;
	Style.Selected = SelectedColor;
	Style.HoverOverSelected = HoverOverSelectedColor;
	Style.HoverOverUnselected = HoverOverUnselectedColor;
	Style.SoftSelected = SoftSelectedColor;
	return Style;
}

void UDynamicMeshElementSelectionUserSettings::SetVisualizerStyle(const FGeometrySelectionVisualizerStyle& InStyle)
{
	const bool bChanged = UnselectedColor != InStyle.Unselected
		|| SelectedColor != InStyle.Selected
		|| HoverOverSelectedColor != InStyle.HoverOverSelected
		|| HoverOverUnselectedColor != InStyle.HoverOverUnselected
		|| SoftSelectedColor != InStyle.SoftSelected;
	if (bChanged == false)
	{
		return;
	}

	UnselectedColor = InStyle.Unselected;
	SelectedColor = InStyle.Selected;
	HoverOverSelectedColor = InStyle.HoverOverSelected;
	HoverOverUnselectedColor = InStyle.HoverOverUnselected;
	SoftSelectedColor = InStyle.SoftSelected;
	SaveConfig();
	ApplyDisplaySettings();
}

void UDynamicMeshElementSelectionUserSettings::SetPointSize(float InPointSize)
{
	const float NewPointSize = FMath::Max(0.0f, InPointSize);
	if (PointSize == NewPointSize)
	{
		return;
	}

	PointSize = NewPointSize;
	SaveConfig();
	ApplyDisplaySettings();
}

void UDynamicMeshElementSelectionUserSettings::SetLineWidth(float InLineWidth)
{
	const float NewLineWidth = FMath::Max(0.0f, InLineWidth);
	if (LineWidth == NewLineWidth)
	{
		return;
	}

	LineWidth = NewLineWidth;
	SaveConfig();
	ApplyDisplaySettings();
}

void UDynamicMeshElementSelectionUserSettings::SetOccludedBrightness(float InOccludedBrightness)
{
	const float NewOccludedBrightness = FMath::Clamp(InOccludedBrightness, 0.0f, 1.0f);
	if (OccludedBrightness == NewOccludedBrightness)
	{
		return;
	}

	OccludedBrightness = NewOccludedBrightness;
	SaveConfig();
	ApplyDisplaySettings();
}

FDynamicMeshElementSelectionSettings UDynamicMeshElementSelectionUserSettings::GetSelectionSettings() const
{
	using namespace DynamicMeshElementSelectionUserSettingsLocals;

	FDynamicMeshElementSelectionSettings Settings;
	Settings.TopologyType = ToTopologyType(TopologyType);
	Settings.ElementType = ToElementType(ElementType);
	Settings.DragTool = ToDragTool(DragTool);
	Settings.bHitBackFaces = bHitBackFaces;
	Settings.bIncludeOccluded = bIncludeOccluded;
	return Settings;
}

void UDynamicMeshElementSelectionUserSettings::SetSelectionSettings(const FDynamicMeshElementSelectionSettings& InSettings)
{
	if (GetSelectionSettings() == InSettings)
	{
		return;
	}

	TopologyType = static_cast<int32>(InSettings.TopologyType);
	ElementType = static_cast<int32>(InSettings.ElementType);
	DragTool = static_cast<int32>(InSettings.DragTool);
	bHitBackFaces = InSettings.bHitBackFaces;
	bIncludeOccluded = InSettings.bIncludeOccluded;
	SaveConfig();
	OnSelectionSettingsChanged.Broadcast();
}

void UDynamicMeshElementSelectionUserSettings::ApplyDisplaySettings()
{
	SetDynamicMeshSelectableDisplaySettings(PointSize, LineWidth, OccludedBrightness);
	OnDisplaySettingsChanged.Broadcast();
}

PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

#undef LOCTEXT_NAMESPACE
