// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorCommands.h"
#include "DoodleEditorStyle.h"

#define LOCTEXT_NAMESPACE "DoodleEditorCommands"

namespace UE::Doodle
{

FEditorCommands::FEditorCommands()
	: TCommands(TEXT("DoodleEditorCommands")
	, LOCTEXT("ContextDescription", "Doodle Editor")
	, NAME_None
	, FEditorStyle::Get().GetStyleSetName())
{
}

void FEditorCommands::RegisterCommands()
{
	UI_COMMAND(ToggleOpenDoodleCanvas
		, "Toggle Doodle"
		, "Toggle open the Doodle canvas"
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());

	UI_COMMAND(CycleMode
		, "Cycle Mode"
		, "Switches to the next available mode. After the last mode, goes back to the first."
		, EUserInterfaceActionType::Button
		, FInputChord());

	UI_COMMAND(FreeDrawToolsCategory
		, "Drawing Tools"
		, "All the drawing tools available"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(FreeDrawSettingsCategory
		, "Settings"
		, "All the settings available for the drawing tools"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(LineDrawToolsCategory
		, "Line Tools"
		, "All the line tools available"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(LineDrawSettingsCategory
		, "Settings"
		, "All the settings available for the line tools"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(ShapeDrawToolsCategory
		, "Shape Tools"
		, "All the shape tools available"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(ShapeDrawSettingsCategory
		, "Settings"
		, "All the settings available for the shape tools"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(BrushSizesCategory
		, "Brush Sizes"
		, "All the brush sizes available"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(EraserToolsCategory
		, "Eraser Tools"
		, "All the eraser tools available"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(EraserSizesCategory
		, "Eraser Sizes"
		, "All the eraser sizes available"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(EraserSettingsCategory
		, "Settings"
		, "All the settings available for the eraser"
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(ToolSelect
		, "Select"
		, "Select tool can be used to pick individual elements to move around or delete."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(ToolEraser
		, "Eraser"
		, "Erase parts of the drawings. The erased parts move with the drawings."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(ToolFreeDraw
		, "Freeform"
		, "Freeform drawing tool, scribble whatever you want."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(ToolLasso
		, "Lasso"
		, "Draw your own shape that will auto close and fill with a fill / stroke."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(ToolLine
		, "Line"
		, "Draw a straight line, with different line weights."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(ToolArrow
		, "Arrow"
		, "Draw an arrow. Options to draw double ended arrow available."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(ToolArrowBidirectional
		, "Bidirectional Arrow"
		, "Arrow Head is present in both ends"
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());

	UI_COMMAND(ToolEllipse
		, "Ellipse"
		, "Draw an ellipse with translucent fill and outline."
		, EUserInterfaceActionType::RadioButton
		, FInputChord(EModifierKey::Shift, EKeys::E));

	UI_COMMAND(ToolRectangle
		, "Rectangle"
		, "Draw a rectangle with translucent fill and outline."
		, EUserInterfaceActionType::RadioButton
		, FInputChord(EModifierKey::Shift, EKeys::R));

	UI_COMMAND(ToolTriangle
		, "Triangle"
		, "Draw a triangle with translucent fill and outline."
		, EUserInterfaceActionType::RadioButton
		, FInputChord(EModifierKey::Shift, EKeys::T));

	UI_COMMAND(BrushSmall
		, "Small"
		, "Set the brush stroke thickness to small."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(BrushMedium
		, "Medium"
		, "Set the brush stroke thickness to medium."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(BrushLarge
		, "Large"
		, "Set the brush stroke thickness to large."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(EraserSmall
		, "Small"
		, "Set the eraser size to small."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(EraserMedium
		, "Medium"
		, "Set the eraser size to medium."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(EraserLarge
		, "Large"
		, "Set the eraser size to large."
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	UI_COMMAND(ToolEraserOpacity
		, "Opacity"
		, "Sets how much one eraser stroke erases. At 1 it erases fully."
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(ToolEraserHardness
		, "Hardness"
		, "Sets how much of the eraser's width erases at full opacity. Past it, the eraser fades out toward its edge."
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(ToolStrokeOpacity
		, "Stroke Opacity"
		, "Sets the stroke opacity to use."
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(ToolFillOpacity
		, "Fill Opacity"
		, "Sets the fill opacity to use."
		, EUserInterfaceActionType::None
		, FInputChord());

	UI_COMMAND(Reset
		, "Reset Drawings"
		, "Erases all drawings."
		, EUserInterfaceActionType::Button
		, FInputChord());

	UI_COMMAND(Exit
		, "Exit Drawing"
		, "Exits the drawing mode"
		, EUserInterfaceActionType::Button
		, FInputChord(EKeys::Escape));

	UI_COMMAND(Share
		, "Share"
		, "Shares the doodle drawing to one of the available share targets"
		, EUserInterfaceActionType::Button
		, FInputChord());
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
