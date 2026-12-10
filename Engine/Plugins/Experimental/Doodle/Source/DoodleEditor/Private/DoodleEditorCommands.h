// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::Doodle
{

class FEditorCommands : public TCommands<FEditorCommands>
{
public:
	FEditorCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	/** Command to use for opening the doodle canvas in different contexts */
	TSharedPtr<FUICommandInfo> ToggleOpenDoodleCanvas;

	/** Switches the open overlay to its next mode */
	TSharedPtr<FUICommandInfo> CycleMode;

	/** Tool Categories */
	TSharedPtr<FUICommandInfo> FreeDrawToolsCategory;
	TSharedPtr<FUICommandInfo> FreeDrawSettingsCategory;
	TSharedPtr<FUICommandInfo> LineDrawToolsCategory;
	TSharedPtr<FUICommandInfo> LineDrawSettingsCategory;
	TSharedPtr<FUICommandInfo> ShapeDrawToolsCategory;
	TSharedPtr<FUICommandInfo> ShapeDrawSettingsCategory;
	TSharedPtr<FUICommandInfo> BrushSizesCategory;
	TSharedPtr<FUICommandInfo> EraserToolsCategory;
	TSharedPtr<FUICommandInfo> EraserSizesCategory;
	TSharedPtr<FUICommandInfo> EraserSettingsCategory;

	/** Selection mode */
	TSharedPtr<FUICommandInfo> ToolSelect;

	/** Eraser */
	TSharedPtr<FUICommandInfo> ToolEraser;

	/** Free Draw Tools */
	TSharedPtr<FUICommandInfo> ToolFreeDraw;
	TSharedPtr<FUICommandInfo> ToolLasso;

	/** Line Tools */
	TSharedPtr<FUICommandInfo> ToolLine;
	TSharedPtr<FUICommandInfo> ToolArrow;
	TSharedPtr<FUICommandInfo> ToolArrowBidirectional;

	/** Shape Tools */
	TSharedPtr<FUICommandInfo> ToolEllipse;
	TSharedPtr<FUICommandInfo> ToolRectangle;
	TSharedPtr<FUICommandInfo> ToolTriangle;

	/** Brush Sizes */
	TSharedPtr<FUICommandInfo> BrushSmall;
	TSharedPtr<FUICommandInfo> BrushMedium;
	TSharedPtr<FUICommandInfo> BrushLarge;

	/** Eraser Sizes */
	TSharedPtr<FUICommandInfo> EraserSmall;
	TSharedPtr<FUICommandInfo> EraserMedium;
	TSharedPtr<FUICommandInfo> EraserLarge;

	/** Eraser settings */
	TSharedPtr<FUICommandInfo> ToolEraserOpacity;
	TSharedPtr<FUICommandInfo> ToolEraserHardness;

	/** Misc settings */
	TSharedPtr<FUICommandInfo> ToolStrokeOpacity;
	TSharedPtr<FUICommandInfo> ToolFillOpacity;

	/** Misc Canvas Editor commands */
	TSharedPtr<FUICommandInfo> Reset;
	TSharedPtr<FUICommandInfo> Exit;
	TSharedPtr<FUICommandInfo> Share;
};

} // UE::Doodle
