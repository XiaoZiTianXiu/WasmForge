// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

UNREALCANVASGRAPHEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogUnrealCanvasGraphEditor, Log, All);

class FUnrealCanvasGraphEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Tab id of the native canvas editor. Distinct from UnrealCanvasBridge's "UnrealCanvas" web tab, which
	 *  keeps working alongside it -- both open the same canvases from the same server. */
	static const FName CanvasTabId;

	/** Tab id of the workflow face designer. A separate tab rather than a mode of the canvas tab
	 *  because it is an investigation surface, not yet part of the editor's own workflow --
	 *  see SUnrealCanvasFaceDesigner. */
	static const FName FaceDesignerTabId;

private:
	void RegisterTab();
	void UnregisterTab();

	/** Held for the module's lifetime because unregistering it needs the same shared pointer that was
	 *  registered -- the engine's factory list is compared by pointer, not by type. */
	TSharedPtr<struct FUnrealCanvasGraphNodeFactory> NodeFactory;
};
