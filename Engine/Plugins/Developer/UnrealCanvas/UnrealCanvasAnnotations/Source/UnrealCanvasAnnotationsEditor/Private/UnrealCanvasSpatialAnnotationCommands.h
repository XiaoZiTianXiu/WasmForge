// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StaticArray.h"
#include "Framework/Commands/Commands.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"

/** Commands of the 3D annotation Doodle mode */
class FUnrealCanvasSpatialAnnotationCommands : public TCommands<FUnrealCanvasSpatialAnnotationCommands>
{
public:
	FUnrealCanvasSpatialAnnotationCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	/** Command that selects actors and annotations in the viewport, as without the overlay. It cancels placing. */
	TSharedPtr<FUICommandInfo> SelectTool;

	/** Commands that start placing a region of a shape, indexed by EUnrealCanvasAnnotationShape */
	TStaticArray<TSharedPtr<FUICommandInfo>, UnrealCanvasAnnotationShapes::Count> PlaceShapes;

	/** Command that tags the selected actors */
	TSharedPtr<FUICommandInfo> TagActor;

	/** Command that shows or hides the prompt labels in the viewport */
	TSharedPtr<FUICommandInfo> ToggleLabels;

	/** Command that shows or hides the annotation overlay in the viewport */
	TSharedPtr<FUICommandInfo> ToggleOverlay;

	/** Command that opens or closes the annotation list tab */
	TSharedPtr<FUICommandInfo> OpenAnnotationList;

	/** Command that moves the transient annotations into the level, so they save with it */
	TSharedPtr<FUICommandInfo> PersistAnnotations;

	/** Command that removes the selected annotations and the annotations of the selected actors */
	TSharedPtr<FUICommandInfo> RemoveSelected;

	/** Command that removes every annotation in the level */
	TSharedPtr<FUICommandInfo> ClearAll;
};
