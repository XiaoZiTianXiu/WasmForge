// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextWorkspaceSchema.h"

#include "AnimNextEditorModule.h"
#include "Workspace/AnimNextWorkspaceEditorMode.h"
#include "AssetEditorModeManager.h"
#include "IWorkspaceEditor.h"
#include "Engine/PreviewMeshCollection.h"
#include "Engine/SkeletalMesh.h"
#include "StructUtils/InstancedStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextWorkspaceSchema)

#define LOCTEXT_NAMESPACE "AnimNextWorkspaceSchema"

FText UAnimNextWorkspaceSchema::GetDisplayName() const
{
	return LOCTEXT("DisplayName", "UAF Workspace");
}

TConstArrayView<FTopLevelAssetPath> UAnimNextWorkspaceSchema::GetSupportedAssetClassPaths() const
{
	const UE::UAF::Editor::FAnimNextEditorModule& Module = FModuleManager::Get().LoadModuleChecked<UE::UAF::Editor::FAnimNextEditorModule>("UAFEditor");

	return Module.SupportedAssetClasses;
}

void UAnimNextWorkspaceSchema::OnSaveWorkspaceState(TSharedRef<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor, FInstancedStruct& OutWorkspaceState) const
{
	// Starts from the previous state so the meshes still save once the mode has been deactivated
	FAnimNextWorkspaceState State;
	if (const FAnimNextWorkspaceState* PreviousState = OutWorkspaceState.GetPtr<FAnimNextWorkspaceState>())
	{
		State = *PreviousState;
	}

	if (UAnimNextWorkspaceEditorMode* EditorMode = Cast<UAnimNextWorkspaceEditorMode>(InWorkspaceEditor->GetEditorModeManager().GetActiveScriptableMode(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace)))
	{
		State = EditorMode->State;
	}

	if (const UUAFViewportSceneDescription* SceneDescription = Cast<UUAFViewportSceneDescription>(InWorkspaceEditor->GetSceneDescription()))
	{
		State.PreviewMesh = SceneDescription->SkeletalMesh;
		State.AdditionalPreviewMeshes = SceneDescription->AdditionalMeshes;
	}

	OutWorkspaceState = FInstancedStruct::Make(State);
}

void UAnimNextWorkspaceSchema::OnLoadWorkspaceState(TSharedRef< UE::Workspace::IWorkspaceEditor> InWorkspaceEditor, const FInstancedStruct& InWorkspaceState) const
{
	// Activate and set up our mode
	InWorkspaceEditor->GetEditorModeManager().ActivateMode(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace);

	UAnimNextWorkspaceEditorMode* EditorMode = Cast<UAnimNextWorkspaceEditorMode>(InWorkspaceEditor->GetEditorModeManager().GetActiveScriptableMode(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace));
	if(EditorMode == nullptr)
	{
		return;
	}

	const FAnimNextWorkspaceState* State = InWorkspaceState.GetPtr<FAnimNextWorkspaceState>();
	if(State == nullptr)
	{
		return;
	}

	EditorMode->State = *State;

	// Created along with the toolkit's widgets, so already present here
	if (UUAFViewportSceneDescription* SceneDescription = Cast<UUAFViewportSceneDescription>(InWorkspaceEditor->GetSceneDescription()))
	{
		SceneDescription->SkeletalMesh = State->PreviewMesh.LoadSynchronous();
		SceneDescription->AdditionalMeshes = State->AdditionalPreviewMeshes.LoadSynchronous();

		// Written directly, so the change is announced by hand
		SceneDescription->GetOnConfigChanged().Broadcast();
	}
}

#undef LOCTEXT_NAMESPACE
