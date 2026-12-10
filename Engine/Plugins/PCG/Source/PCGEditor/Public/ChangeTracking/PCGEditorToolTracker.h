// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FEditorModeTools;
class ILevelEditor;
class UEdMode;
class UInteractiveTool;
class UInteractiveToolManager;
class UPCGSubsystem;

/** Suppresses runtime PCG output during tool sessions in the level editor. */
class FPCGEditorToolTracker
{
public:
	FPCGEditorToolTracker() = default;
	~FPCGEditorToolTracker();

	FPCGEditorToolTracker(const FPCGEditorToolTracker&) = delete;
	FPCGEditorToolTracker& operator=(const FPCGEditorToolTracker&) = delete;

	/** Pause runtime generation while a tool of the given editor mode is active. Reference counted, so balance each call with UnregisterMode(). */
	PCGEDITOR_API void RegisterMode(FName InModeID);

	/** Release a registration made by RegisterMode(). Releases any pause the mode is currently holding. */
	PCGEDITOR_API void UnregisterMode(FName InModeID);

	/** Start watching the given level editor. */
	void AttachToLevelEditor(const TSharedRef<ILevelEditor>& InLevelEditor);

	/** Stop watching the attached level editor, releasing any pause currently held. */
	void DetachFromLevelEditor();

private:
	struct FTrackedMode
	{
		/** Reference counted so overlapping registrations do not cancel each other out. */
		int32 RegistrationCount = 0;

		TWeakObjectPtr<UEdMode> Mode;
		TWeakObjectPtr<UInteractiveToolManager> ToolManager;
		TWeakObjectPtr<UPCGSubsystem> PausedSubsystem;
	};

	void OnEditorModeIDChanged(const FName& ModeID, bool bIsEntering);
	void TrackMode(FName ModeID);
	void UntrackMode(FTrackedMode& TrackedMode);
	void OnToolStarted(UInteractiveToolManager* ToolManager, UInteractiveTool* Tool, FName ModeID);
	void OnToolEnded(UInteractiveToolManager* ToolManager, UInteractiveTool* Tool, FName ModeID);
	void ReleasePause(FTrackedMode& TrackedMode);

	TWeakPtr<FEditorModeTools> ModeTools;
	TMap<FName, FTrackedMode> TrackedModes;
};

