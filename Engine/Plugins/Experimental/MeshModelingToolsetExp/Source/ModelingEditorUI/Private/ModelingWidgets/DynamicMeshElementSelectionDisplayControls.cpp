// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelingWidgets/DynamicMeshElementSelectionDisplayControls.h"

#include "InputCoreTypes.h"
#include "Selection/DynamicMeshElementSelectionUserSettings.h"
#include "Selection/GeometrySelectionVisualizer.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Colors/SColorPicker.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "DynamicMeshElementSelectionDisplayControls"

namespace UE::ModelingUI
{

namespace DynamicMeshElementSelectionDisplayControlsLocals
{

constexpr float ColorBlockSize = 16.0f;

using FStyleColor = FLinearColor UE::Geometry::FGeometrySelectionVisualizerStyle::*;

struct FColorButton
{
	FText ToolTip;
	FStyleColor Color;
};

[[nodiscard]] static TSharedRef<SWidget> MakeColorControls(const TWeakPtr<SWidget>& InColorPickerParent)
{
	using UE::Geometry::FGeometrySelectionVisualizerStyle;

	const FColorButton ColorButtons[] =
	{
		{ LOCTEXT("UnselectedColorToolTip", "Unselected elements"), &FGeometrySelectionVisualizerStyle::Unselected },
		{ LOCTEXT("SelectedColorToolTip", "Selected elements"), &FGeometrySelectionVisualizerStyle::Selected },
		{ LOCTEXT("HoverOverUnselectedColorToolTip", "Hovered unselected elements"), &FGeometrySelectionVisualizerStyle::HoverOverUnselected },
		{ LOCTEXT("HoverOverSelectedColorToolTip", "Hovered selected elements"), &FGeometrySelectionVisualizerStyle::HoverOverSelected },
		{ LOCTEXT("SoftSelectedColorToolTip", "Soft selected elements"), &FGeometrySelectionVisualizerStyle::SoftSelected },
	};

	TSharedRef<SHorizontalBox> ColorRow = SNew(SHorizontalBox);
	for (const FColorButton& ColorButton : ColorButtons)
	{
		const FStyleColor Color = ColorButton.Color;
		ColorRow->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
		[
			SNew(SColorBlock)
			.ToolTipText(ColorButton.ToolTip)
			.Size(FVector2D(ColorBlockSize, ColorBlockSize))
			.AlphaDisplayMode(EColorBlockAlphaDisplayMode::Ignore)
			.Color_Lambda([Color]()
			{
				return GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetVisualizerStyle().*Color;
			})
			.OnMouseButtonDown_Lambda([InColorPickerParent, Color](const FGeometry&, const FPointerEvent& InMouseEvent)
			{
				if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
				{
					return FReply::Unhandled();
				}

				FColorPickerArgs PickerArgs;
				PickerArgs.bUseAlpha = false;
				PickerArgs.ParentWidget = InColorPickerParent.Pin();
				PickerArgs.InitialColor = GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetVisualizerStyle().*Color;
				PickerArgs.OnColorCommitted = FOnLinearColorValueChanged::CreateLambda([Color](FLinearColor InNewColor)
				{
					UDynamicMeshElementSelectionUserSettings* Settings = GetMutableDefault<UDynamicMeshElementSelectionUserSettings>();
					FGeometrySelectionVisualizerStyle Style = Settings->GetVisualizerStyle();
					InNewColor.A = (Style.*Color).A;
					Style.*Color = InNewColor;
					Settings->SetVisualizerStyle(Style);
				});
				OpenColorPicker(PickerArgs);
				return FReply::Handled();
			})
		];
	}

	return ColorRow;
}

} // namespace DynamicMeshElementSelectionDisplayControlsLocals

TArray<FDynamicMeshElementSelectionDisplayControl> MakeDynamicMeshElementSelectionDisplayControls(
	const TSharedPtr<SWidget>& InColorPickerParent)
{
	using namespace DynamicMeshElementSelectionDisplayControlsLocals;

	TArray<FDynamicMeshElementSelectionDisplayControl> Controls;

	Controls.Add({ TEXT("PointSize"), LOCTEXT("PointSizeLabel", "Points"),
		SNew(SSpinBox<float>)
		.ToolTipText(LOCTEXT("PointSizeToolTip", "Point diameter in pixels. Zero hides points."))
		.MinValue(0.0f)
		.MaxSliderValue(20.0f)
		.Delta(0.5f)
		.Value_Lambda([]()
		{
			return GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetPointSize();
		})
		.OnValueChanged_Lambda([](float InPointSize)
		{
			GetMutableDefault<UDynamicMeshElementSelectionUserSettings>()->SetPointSize(InPointSize);
		}) });

	Controls.Add({ TEXT("LineWidth"), LOCTEXT("LineWidthLabel", "Lines"),
		SNew(SSpinBox<float>)
		.ToolTipText(LOCTEXT("LineWidthToolTip", "Line width in pixels. Zero hides lines."))
		.MinValue(0.0f)
		.MaxSliderValue(10.0f)
		.Delta(0.25f)
		.Value_Lambda([]()
		{
			return GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetLineWidth();
		})
		.OnValueChanged_Lambda([](float InLineWidth)
		{
			GetMutableDefault<UDynamicMeshElementSelectionUserSettings>()->SetLineWidth(InLineWidth);
		}) });

	Controls.Add({ TEXT("OccludedBrightness"), LOCTEXT("OccludedBrightnessLabel", "Occluded"),
		SNew(SSpinBox<float>)
		.ToolTipText(LOCTEXT("OccludedBrightnessToolTip",
			"Brightness of elements behind the mesh, which are only drawn in wireframe view modes. One draws them like visible elements."))
		.MinValue(0.0f)
		.MaxValue(1.0f)
		.Delta(0.05f)
		.Value_Lambda([]()
		{
			return GetDefault<UDynamicMeshElementSelectionUserSettings>()->GetOccludedBrightness();
		})
		.OnValueChanged_Lambda([](float InOccludedBrightness)
		{
			GetMutableDefault<UDynamicMeshElementSelectionUserSettings>()->SetOccludedBrightness(InOccludedBrightness);
		}) });

	Controls.Add({ TEXT("Colors"), LOCTEXT("ColorsLabel", "Colors"), MakeColorControls(InColorPickerParent) });

	return Controls;
}

} // namespace UE::ModelingUI

#undef LOCTEXT_NAMESPACE
