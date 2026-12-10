// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChangeTracking/PCGEditorToolTracker.h"

#include "Subsystems/PCGSubsystem.h"

#include "EditorModeManager.h"
#include "ILevelEditor.h"
#include "InteractiveToolManager.h"
#include "Engine/World.h"
#include "Tools/UEdMode.h"

FPCGEditorToolTracker::~FPCGEditorToolTracker()
{
	DetachFromLevelEditor();
}

void FPCGEditorToolTracker::RegisterMode(FName InModeID)
{
	if (InModeID.IsNone())
	{
		return;
	}

	FTrackedMode& TrackedMode = TrackedModes.FindOrAdd(InModeID);
	if (++TrackedMode.RegistrationCount == 1)
	{
		TrackMode(InModeID);
	}
}

void FPCGEditorToolTracker::UnregisterMode(FName InModeID)
{
	FTrackedMode* TrackedMode = TrackedModes.Find(InModeID);
	if (!ensure(TrackedMode))
	{
		return;
	}

	if (--TrackedMode->RegistrationCount <= 0)
	{
		UntrackMode(*TrackedMode);
		TrackedModes.Remove(InModeID);
	}
}

void FPCGEditorToolTracker::AttachToLevelEditor(const TSharedRef<ILevelEditor>& InLevelEditor)
{
	DetachFromLevelEditor();

	FEditorModeTools& LevelEditorModeTools = InLevelEditor->GetEditorModeManager();
	ModeTools = LevelEditorModeTools.AsWeak();

	LevelEditorModeTools.OnEditorModeIDChanged().AddRaw(this, &FPCGEditorToolTracker::OnEditorModeIDChanged);

	for (TPair<FName, FTrackedMode>& Entry : TrackedModes)
	{
		TrackMode(Entry.Key);
	}
}

void FPCGEditorToolTracker::DetachFromLevelEditor()
{
	if (TSharedPtr<FEditorModeTools> PinnedModeTools = ModeTools.Pin())
	{
		PinnedModeTools->OnEditorModeIDChanged().RemoveAll(this);
	}
	ModeTools.Reset();

	for (TPair<FName, FTrackedMode>& Entry : TrackedModes)
	{
		UntrackMode(Entry.Value);
	}
}

void FPCGEditorToolTracker::OnEditorModeIDChanged(const FName& ModeID, bool bIsEntering)
{
	if (FTrackedMode* TrackedMode = TrackedModes.Find(ModeID))
	{
		if (bIsEntering)
		{
			TrackMode(ModeID);
		}
		else
		{
			UntrackMode(*TrackedMode);
		}
	}
}

void FPCGEditorToolTracker::TrackMode(FName ModeID)
{
	TSharedPtr<FEditorModeTools> PinnedModeTools = ModeTools.Pin();
	if (!PinnedModeTools)
	{
		return;
	}

	UEdMode* Mode = PinnedModeTools->GetActiveScriptableMode(ModeID);
	UInteractiveToolManager* ToolManager = Mode ? Mode->GetToolManager(EToolsContextScope::EdMode) : nullptr;
	if (!ToolManager)
	{
		return;
	}

	FTrackedMode& TrackedMode = TrackedModes.FindChecked(ModeID);
	// Each mode entry creates a new tool manager, avoid duplicate bindings if tracking is requested again.
	if (TrackedMode.ToolManager.Get() != ToolManager)
	{
		UntrackMode(TrackedMode);
		TrackedMode.Mode = Mode;
		TrackedMode.ToolManager = ToolManager;
		ToolManager->OnToolStarted.AddRaw(this, &FPCGEditorToolTracker::OnToolStarted, ModeID);
		ToolManager->OnToolEnded.AddRaw(this, &FPCGEditorToolTracker::OnToolEnded, ModeID);
	}

	// A mode can start its default tool before broadcasting that it has entered.
	if (UInteractiveTool* ActiveTool = ToolManager->GetActiveTool(EToolSide::Mouse))
	{
		OnToolStarted(ToolManager, ActiveTool, ModeID);
	}
}

void FPCGEditorToolTracker::UntrackMode(FTrackedMode& TrackedMode)
{
	if (UInteractiveToolManager* ToolManager = TrackedMode.ToolManager.Get())
	{
		ToolManager->OnToolStarted.RemoveAll(this);
		ToolManager->OnToolEnded.RemoveAll(this);
	}

	// Mode deactivation can precede tool shutdown, so the end notification may not reach us.
	ReleasePause(TrackedMode);
	TrackedMode.ToolManager.Reset();
	TrackedMode.Mode.Reset();
}

void FPCGEditorToolTracker::OnToolStarted(UInteractiveToolManager* ToolManager, UInteractiveTool* Tool, FName ModeID)
{
	FTrackedMode& TrackedMode = TrackedModes.FindChecked(ModeID);
	if (TrackedMode.ToolManager.Get() != ToolManager || TrackedMode.PausedSubsystem.IsValid())
	{
		return;
	}

	UEdMode* Mode = TrackedMode.Mode.Get();
	UWorld* World = Mode ? Mode->GetWorld() : nullptr;
	if (World && World->WorldType == EWorldType::Editor)
	{
		// Only record the subsystem when a pause request was actually taken, otherwise we would release one that was never made.
		if (UPCGSubsystem* Subsystem = World->GetSubsystem<UPCGSubsystem>(); Subsystem && Subsystem->PauseRuntimeGeneration())
		{
			TrackedMode.PausedSubsystem = Subsystem;
		}
	}
}

void FPCGEditorToolTracker::OnToolEnded(UInteractiveToolManager* ToolManager, UInteractiveTool* Tool, FName ModeID)
{
	FTrackedMode& TrackedMode = TrackedModes.FindChecked(ModeID);
	if (TrackedMode.ToolManager.Get() == ToolManager)
	{
		ReleasePause(TrackedMode);
	}
}

void FPCGEditorToolTracker::ReleasePause(FTrackedMode& TrackedMode)
{
	if (UPCGSubsystem* Subsystem = TrackedMode.PausedSubsystem.Get())
	{
		Subsystem->ResumeRuntimeGeneration();
	}
	TrackedMode.PausedSubsystem.Reset();
}

