// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


class FExtender;
class FToolBarBuilder;
class UToolMenu;

namespace UE::RenderGrid
{
	class IRenderGridEditor;
}


namespace UE::RenderGrid::Private
{
	/**
	 * Handles all of the toolbar related construction for the render grid blueprint editor.
	 */
	class FRenderGridBlueprintEditorToolbar : public TSharedFromThis<FRenderGridBlueprintEditorToolbar>
	{
	public:
		FRenderGridBlueprintEditorToolbar(TSharedPtr<IRenderGridEditor>& InRenderGridEditor);

		/** Adds the mode-switch UI to the editor. */
		void AddRenderGridBlueprintEditorModesToolbar(TSharedPtr<FExtender> Extender);

		/** Adds the toolbar for the listing mode to the editor. */
		void AddListingModeToolbar(UToolMenu* InMenu);

		/** Adds the toolbar for the logic mode to the editor. */
		void AddLogicModeToolbar(UToolMenu* InMenu);

	public:
		/** Creates the mode-switch UI. */
		void FillRenderGridBlueprintEditorModesToolbar(FToolBarBuilder& ToolbarBuilder);
		TWeakPtr<IRenderGridEditor> BlueprintEditorWeakPtr;
	};
}
