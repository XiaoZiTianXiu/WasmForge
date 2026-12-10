// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/LazySingleton.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"
#include "Styling/ToolBarStyle.h"

namespace UE::Doodle
{

FEditorStyle& FEditorStyle::Get()
{
	return TLazySingleton<FEditorStyle>::Get();
}

void FEditorStyle::TearDown()
{
	TLazySingleton<FEditorStyle>::TearDown();
}

FEditorStyle::FEditorStyle()
	: FSlateStyleSet(TEXT("DoodleEditorStyle"))
{
	ParentStyleName = FAppStyle::GetAppStyleSetName();

	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME);
	check(Plugin.IsValid());

	ContentRootDir = Plugin->GetBaseDir() / TEXT("Resources/Editor");

	Set("Icons.DebugCanvasTab", new IMAGE_BRUSH_SVG("Toolbox/GreasePencil", CoreStyleConstants::Icon16x16));

	SetToolboxStyles();

	Set("ClassIcon.DoodleSceneObject", new IMAGE_BRUSH_SVG("Toolbox/GreasePencil", CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToggleOpenDoodleCanvas", new IMAGE_BRUSH_SVG("Toolbox/GreasePencil", CoreStyleConstants::Icon16x16));

	// Tool commands
	Set("DoodleEditorCommands.ToolSelect"   , new IMAGE_BRUSH_SVG("Toolbox/Select"      , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolEraser"   , new IMAGE_BRUSH_SVG("Toolbox/Eraser"      , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolFreeDraw" , new IMAGE_BRUSH_SVG("Toolbox/GreasePencil", CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolLasso"    , new IMAGE_BRUSH_SVG("Toolbox/Lasso"       , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolLine"     , new IMAGE_BRUSH_SVG("Toolbox/Line"        , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolArrow"    , new IMAGE_BRUSH_SVG("Toolbox/Arrow"       , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolEllipse"  , new IMAGE_BRUSH_SVG("Toolbox/Ellipse"     , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolRectangle", new IMAGE_BRUSH_SVG("Toolbox/Rectangle"   , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolTriangle" , new IMAGE_BRUSH_SVG("Toolbox/Triangle"    , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.BrushSmall"   , new IMAGE_BRUSH_SVG("Toolbox/BrushSmall"  , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.BrushMedium"  , new IMAGE_BRUSH_SVG("Toolbox/BrushMedium" , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.BrushLarge"   , new IMAGE_BRUSH_SVG("Toolbox/BrushLarge"  , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.EraserSmall"  , new IMAGE_BRUSH_SVG("Toolbox/BrushSmall"  , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.EraserMedium" , new IMAGE_BRUSH_SVG("Toolbox/BrushMedium" , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.EraserLarge"  , new IMAGE_BRUSH_SVG("Toolbox/BrushLarge"  , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.Reset"        , new IMAGE_BRUSH_SVG("Toolbox/Reset"       , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.Exit"         , new IMAGE_BRUSH_SVG("Toolbox/Exit"        , CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.Share"        , new IMAGE_BRUSH_SVG("Toolbox/Share"       , CoreStyleConstants::Icon16x16));

	// Tool settings commands
	Set("DoodleEditorCommands.ToolArrowBidirectional", new IMAGE_BRUSH_SVG("Toolbox/Arrow", CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolStrokeOpacity", new IMAGE_BRUSH_SVG("Toolbox/FillOpacity", CoreStyleConstants::Icon16x16)); // TODO: Missing SVG for StrokeOpacity
	Set("DoodleEditorCommands.ToolFillOpacity", new IMAGE_BRUSH_SVG("Toolbox/FillOpacity", CoreStyleConstants::Icon16x16));
	Set("DoodleEditorCommands.ToolEraserOpacity", new IMAGE_BRUSH_SVG("Toolbox/FillOpacity", CoreStyleConstants::Icon16x16)); // TODO: Missing SVG for EraserOpacity
	Set("DoodleEditorCommands.ToolEraserHardness", new IMAGE_BRUSH_SVG("Toolbox/Hardness", CoreStyleConstants::Icon16x16));

	// Modes
	Set("DoodleEditor.DefaultMode", new IMAGE_BRUSH_SVG("Toolbox/GreasePencil", CoreStyleConstants::Icon16x16));

	// Misc
	Set("DoodleEditor.SaveImage", new IMAGE_BRUSH_SVG("Toolbox/SaveImage", CoreStyleConstants::Icon16x16));
}

void FEditorStyle::SetToolboxStyles()
{
	Set("ToolboxBorder", new FSlateRoundedBoxBrush(FStyleColors::Panel, 8.f, FStyleColors::DropdownOutline, 2.f));

	const FToolBarStyle SlimToolbarStyle = FAppStyle::Get().GetWidgetStyle<FToolBarStyle>("SlimToolBar");

	Set("ToolboxStyle", FToolBarStyle(SlimToolbarStyle)
		.SetShowLabels(false)
		.SetSeparatorBrush(FSlateColorBrush(FStyleColors::DropdownOutline))
		.SetSeparatorPadding(FMargin(4.f, 0.f))
		.SetSeparatorThickness(1.f)
		.SetBackground(FSlateNoResource())
		.SetToggleButtonStyle(FCheckBoxStyle(SlimToolbarStyle.ToggleButton)
		.SetCheckedImage(FSlateNoResource())
		.SetCheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::Hover, 4.f))
		.SetCheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, 4.f))
		.SetCheckedForegroundColor(FStyleColors::AccentBlue)
		.SetCheckedHoveredForegroundColor(FStyleColors::AccentBlue)
		.SetCheckedPressedForegroundColor(FStyleColors::AccentBlue)));

	const FVector4 LeftCorners(4.f, 0.f, 0.f, 4.f);
	const FVector4 RightCorners(0.f, 4.f, 4.f, 0.f);

	const FCheckBoxStyle SplitToggleButton = FCheckBoxStyle(SlimToolbarStyle.ToggleButton)
		.SetPadding(FMargin(6.f))
		.SetUncheckedImage(FSlateNoResource())
		.SetUncheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::Hover, LeftCorners))
		.SetUncheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, LeftCorners))
		.SetCheckedImage(FSlateNoResource())
		.SetCheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::Hover, LeftCorners))
		.SetCheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, LeftCorners))
		.SetCheckedForegroundColor(FStyleColors::AccentBlue)
		.SetCheckedHoveredForegroundColor(FStyleColors::AccentBlue)
		.SetCheckedPressedForegroundColor(FStyleColors::AccentBlue);

	const FButtonStyle SplitComboInnerButton = FButtonStyle(SlimToolbarStyle.ComboButtonStyle.ButtonStyle)
		.SetNormal(FSlateNoResource())
		.SetHovered(FSlateRoundedBoxBrush(FStyleColors::Hover, RightCorners))
		.SetPressed(FSlateRoundedBoxBrush(FStyleColors::Header, RightCorners))
		.SetNormalPadding(FMargin(0.f))
		.SetPressedPadding(FMargin(0.f));

	const FComboButtonStyle SplitComboButton = FComboButtonStyle(SlimToolbarStyle.ComboButtonStyle)
		.SetButtonStyle(SplitComboInnerButton)
		.SetContentPadding(FMargin(0.f))
		.SetDownArrowImage(IMAGE_BRUSH_SVG("ChevronDown", CoreStyleConstants::Icon16x16))
		.SetDownArrowPadding(FMargin(0.f));

	Set("ToolboxStyle.SplitToggleButton", SplitToggleButton);
	Set("ToolboxStyle.SplitComboButton", SplitComboButton);

	constexpr float CornerRadius = 6.f;

	Set("Toolbox.ColorBar.ListView", FTableViewStyle(FAppStyle::Get().GetWidgetStyle<FTableViewStyle>("ListView"))
		.SetBackgroundBrush(FSlateNoResource()));

	Set("Toolbox.ColorBar.Row", FTableRowStyle(FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("TableView.Row"))
		.SetSelectorFocusedBrush(FSlateNoResource())
		.SetEvenRowBackgroundBrush(FSlateNoResource())
		.SetOddRowBackgroundBrush(FSlateNoResource())
		.SetEvenRowBackgroundHoveredBrush(FSlateRoundedBoxBrush(FStyleColors::Hover, CornerRadius))
		.SetOddRowBackgroundHoveredBrush(FSlateRoundedBoxBrush(FStyleColors::Hover, CornerRadius))
		.SetActiveBrush(FSlateRoundedBoxBrush(FStyleColors::Select, CornerRadius))
		.SetActiveHoveredBrush(FSlateRoundedBoxBrush(FStyleColors::Select, CornerRadius))
		.SetInactiveBrush(FSlateRoundedBoxBrush(FStyleColors::SelectInactive, CornerRadius))
		.SetInactiveHoveredBrush(FSlateRoundedBoxBrush(FStyleColors::SelectInactive, CornerRadius))
		.SetActiveHighlightedBrush(FSlateRoundedBoxBrush(FStyleColors::Select, CornerRadius))
		.SetInactiveHighlightedBrush(FSlateRoundedBoxBrush(FStyleColors::SelectInactive, CornerRadius)));
}

} // UE::Doodle
