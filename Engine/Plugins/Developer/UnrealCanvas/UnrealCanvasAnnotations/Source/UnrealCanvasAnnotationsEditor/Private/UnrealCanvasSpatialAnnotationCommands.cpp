// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationCommands.h"
#include "DoodleEditorFunctions.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"
#include "UnrealCanvasSpatialAnnotationStyle.h"
#include "UObject/Class.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasSpatialAnnotationCommands"

namespace
{
	/** Returns the level viewport's binding context, or NAME_None where it is not registered, as in commandlets */
	FName GetParentContextName()
	{
		const FName LevelViewportContextName("LevelViewport");
		return FInputBindingManager::Get().GetContextByName(LevelViewportContextName).IsValid() ? LevelViewportContextName : NAME_None;
	}

	/** Returns the engine's Modeling icon of the shape, as the Content Browser shows primitives */
	FSlateIcon GetShapeIcon(EUnrealCanvasAnnotationShape InShape)
	{
		const FName AppStyleSetName = FAppStyle::GetAppStyleSetName();
		switch (InShape)
		{
		case EUnrealCanvasAnnotationShape::Sphere:
			return FSlateIcon(AppStyleSetName, "ContentBrowser.PrimitiveSphere");

		case EUnrealCanvasAnnotationShape::Cylinder:
			return FSlateIcon(AppStyleSetName, "ContentBrowser.PrimitiveCylinder");

		case EUnrealCanvasAnnotationShape::Cone:
			return FSlateIcon(FUnrealCanvasSpatialAnnotationStyle::Get().GetStyleSetName(), "UnrealCanvasSpatialAnnotation.Cone");

		case EUnrealCanvasAnnotationShape::Plane:
			return FSlateIcon(AppStyleSetName, "ContentBrowser.PrimitivePlane");

		case EUnrealCanvasAnnotationShape::Cube:
			return FSlateIcon(AppStyleSetName, "ContentBrowser.PrimitiveCube");

		default:
			return FSlateIcon();
		}
	}
}

FUnrealCanvasSpatialAnnotationCommands::FUnrealCanvasSpatialAnnotationCommands()
	: TCommands("UnrealCanvasSpatialAnnotation"
	, LOCTEXT("ContextDescription", "3D Annotation")
	, GetParentContextName()
	, FAppStyle::GetAppStyleSetName())
{
}

void FUnrealCanvasSpatialAnnotationCommands::RegisterCommands()
{
	const FName AppStyleSetName = FAppStyle::GetAppStyleSetName();
	const FName DoodleStyleSetName = UE::Doodle::GetEditorStyleName();

	FUICommandInfo::MakeCommandInfo(AsShared()
		, SelectTool
		, "SelectTool"
		, LOCTEXT("SelectTool", "Select")
		, LOCTEXT("SelectTool_ToolTip", "Selects actors and annotations in the viewport. Cancels placing a region.")
		, FSlateIcon(DoodleStyleSetName, "DoodleEditorCommands.ToolSelect")
		, EUserInterfaceActionType::RadioButton
		, FInputChord());

	for (int32 ShapeIndex = 0; ShapeIndex < UnrealCanvasAnnotationShapes::Count; ++ShapeIndex)
	{
		const FString ShapeName = UnrealCanvasAnnotationShapes::Name(static_cast<EUnrealCanvasAnnotationShape>(ShapeIndex));
		const FText ShapeText = StaticEnum<EUnrealCanvasAnnotationShape>()->GetDisplayNameTextByValue(ShapeIndex);

		FUICommandInfo::MakeCommandInfo(AsShared()
			, PlaceShapes[ShapeIndex]
			, *(TEXT("Place") + ShapeName)
			, ShapeText
			, FText::Format(LOCTEXT("PlaceShape_ToolTip", "A {0} annotation region follows the mouse in the viewport. Click to place it on the surface under the cursor, in the active group. Esc cancels."), ShapeText.ToLower())
			, GetShapeIcon(static_cast<EUnrealCanvasAnnotationShape>(ShapeIndex))
			, EUserInterfaceActionType::Button
			, FInputChord());
	}

	FUICommandInfo::MakeCommandInfo(AsShared()
		, TagActor
		, "TagActor"
		, LOCTEXT("TagActor", "Tag Actor")
		, LOCTEXT("TagActor_ToolTip", "Tags the selected actors. Each joins the active group: it is colored in the overlay and counted in the matte. A new tag has no prompt. An annotated actor keeps its prompt.")
		, FSlateIcon(FUnrealCanvasSpatialAnnotationStyle::Get().GetStyleSetName(), "UnrealCanvasSpatialAnnotation.TagActor")
		, EUserInterfaceActionType::Button
		, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared()
		, ToggleLabels
		, "ToggleLabels"
		, LOCTEXT("ToggleLabels", "Labels")
		, LOCTEXT("ToggleLabels_ToolTip", "Draws the prompt labels over the annotations in the viewport.")
		, FSlateIcon(AppStyleSetName, "ClassIcon.TextRenderActor")
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared()
		, ToggleOverlay
		, "ToggleOverlay"
		, LOCTEXT("ToggleOverlay", "Overlay")
		, LOCTEXT("ToggleOverlay_ToolTip", "Draws the annotation overlay in the active perspective viewport. Display only: the captured scene color stays clean.")
		, FSlateIcon(AppStyleSetName, "Icons.Color")
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared()
		, OpenAnnotationList
		, "OpenAnnotationList"
		, LOCTEXT("OpenAnnotationList", "Annotation List")
		, LOCTEXT("OpenAnnotationList_ToolTip", "Shows or hides the Annotations list of every annotation in the level. Annotation actors are not shown in the Scene Outliner.")
		, FSlateIcon(FUnrealCanvasSpatialAnnotationStyle::Get().GetStyleSetName(), "UnrealCanvasSpatialAnnotation.AnnotationList")
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared()
		, PersistAnnotations
		, "PersistAnnotations"
		, LOCTEXT("PersistAnnotations", "Persist to Level")
		, LOCTEXT("PersistAnnotations_ToolTip", "Commits the transient annotations into the level so they save with it, and marks the level dirty. Shown only while there are transient annotations.")
		, FSlateIcon(AppStyleSetName, "Icons.Save")
		, EUserInterfaceActionType::Button
		, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared()
		, RemoveSelected
		, "RemoveSelected"
		, LOCTEXT("RemoveSelected", "Remove Selected")
		, LOCTEXT("RemoveSelected_ToolTip", "Removes the selected annotations and the annotations of the selected scene actors. Scene actors are never deleted.")
		, FSlateIcon(AppStyleSetName, "Icons.MinusCircle")
		, EUserInterfaceActionType::Button
		, FInputChord());

	FUICommandInfo::MakeCommandInfo(AsShared()
		, ClearAll
		, "ClearAll"
		, LOCTEXT("ClearAll", "Clear All")
		, LOCTEXT("ClearAll_ToolTip", "Removes every annotation in the scene.")
		, FSlateIcon(DoodleStyleSetName, "DoodleEditorCommands.Reset")
		, EUserInterfaceActionType::Button
		, FInputChord());
}

#undef LOCTEXT_NAMESPACE
