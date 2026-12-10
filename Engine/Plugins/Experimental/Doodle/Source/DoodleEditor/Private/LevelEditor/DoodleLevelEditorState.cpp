// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleLevelEditorState.h"
#include "DoodleEditorAnalytics.h"
#include "DoodleLog.h"
#include "LevelEditor.h"
#include "Modes/DoodleEditorDefaultMode.h"
#include "Modules/ModuleManager.h"
#include "SLevelViewport.h"
#include "Viewport/DoodleEditorViewportFunctions.h"
#include "Widgets/SDoodleEditorOverlay.h"

#define LOCTEXT_NAMESPACE "DoodleLevelEditorState"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Innermost capture scope, or null outside of capture scope */
const FDoodleLevelEditorStateCaptureScope* GCaptureScope = nullptr;

FLevelEditorModule& GetLevelEditorModule()
{
	return FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
}

} // Anonymous namespace
} // Private

FDoodleLevelEditorStateCaptureScope::FDoodleLevelEditorStateCaptureScope(TSharedPtr<const SEditorViewport> InEditorViewport)
	: EditorViewportWeak(InEditorViewport)
	, PreviousScope(Private::GCaptureScope)
{
	Private::GCaptureScope = this;
}

FDoodleLevelEditorStateCaptureScope::~FDoodleLevelEditorStateCaptureScope()
{
	Private::GCaptureScope = PreviousScope;
}

TSharedPtr<const SEditorViewport> FDoodleLevelEditorStateCaptureScope::GetEditorViewport() const
{
	return EditorViewportWeak.Pin();
}

FText UDoodleLevelEditorState::GetCategoryText() const
{
	return LOCTEXT("CategoryText", "Doodle");
}

UEditorState::FOperationResult UDoodleLevelEditorState::CaptureState()
{
	if (!Private::GCaptureScope)
	{
		return FOperationResult(FOperationResult::Skipped, LOCTEXT("CaptureStateSkipped_OutOfScope", "Doodle drawing not captured. Outside of Doodle Level Editor State Capture Scope."));
	}

	const TSharedPtr<const SEditorViewport> EditorViewport = Private::GCaptureScope->GetEditorViewport();
	if (!EditorViewport.IsValid())
	{
		return FOperationResult(FOperationResult::Failure, LOCTEXT("CaptureStateFailure_NoViewport", "Viewport not found"));
	}

	if (const FDoodleScene* FoundScene = FindViewportScratchScene(EditorViewport))
	{
		Scene = *FoundScene;
		return FOperationResult(FOperationResult::Success);
	}

	// We should not fail capturing state if a scene is not found.
	Scene.Reset();
	return FOperationResult(FOperationResult::Skipped, LOCTEXT("CaptureStateSkipped_NoDrawing", "Doodle scene not found"));
}

UEditorState::FOperationResult UDoodleLevelEditorState::RestoreState() const
{
	FLevelEditorModule& LevelEditorModule = Private::GetLevelEditorModule();

	if (TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule.GetFirstLevelEditor())
	{
		RestoreCanvasState(LevelEditor);
	}
	else if (!OnLevelEditorCreatedDelegateHandle.IsValid())
	{
		OnLevelEditorCreatedDelegateHandle = LevelEditorModule.OnLevelEditorCreated().AddUObject(this, &UDoodleLevelEditorState::RestoreCanvasState);
	}

	return FOperationResult(FOperationResult::Success);
}

void UDoodleLevelEditorState::RestoreCanvasState(TSharedPtr<ILevelEditor> InLevelEditor) const
{
	if (OnLevelEditorCreatedDelegateHandle.IsValid())
	{
		Private::GetLevelEditorModule().OnLevelEditorCreated().Remove(OnLevelEditorCreatedDelegateHandle);
		OnLevelEditorCreatedDelegateHandle.Reset();
	}

	if (!InLevelEditor.IsValid())
	{
		return;
	}

	TSharedPtr<SLevelViewport> LevelViewport = InLevelEditor->GetActiveViewportInterface();
	if (!LevelViewport.IsValid())
	{
		return;
	}

	const TSharedPtr<SEditorOverlay> Overlay = OpenViewportOverlay(LevelViewport);
	if (!Overlay.IsValid())
	{
		return;
	}

	// The drawing loads into the default mode even while another mode is active
	if (const TSharedPtr<FDefaultMode> DefaultMode = Overlay->FindOrCreateMode<FDefaultMode>())
	{
		DefaultMode->ModifyScratchScene(LOCTEXT("RestoreDoodle", "Restore Doodle Scene"),
			[&Scene=Scene](FDoodleScene& OutScene)->bool
			{
				OutScene = Scene.IsSet() ? *Scene : FDoodleScene();
				OutScene.MarkDirty(); // Generate a new change id for the scene.
				return true;
			}
			, /*bTransact*/false);

		DefaultMode->ResetDrawOrder();

		Analytics::RecordLoadWorldBookmark();
	}
	else if (Scene.IsSet())
	{
		UE_LOGF(LogDoodle, Log, "World bookmark contains Doodle drawing, but the overlay has no default mode to load it into.");
	}
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
