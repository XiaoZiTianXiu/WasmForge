// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkspaceViewportController.h"

#define UE_API UAFEDITOR_API

class AActor;
class FAdvancedPreviewScene;
class USkeletalMesh;
class UUAFComponent;
class UUAFViewportSceneDescription;

namespace UE::UAF::Editor
{

// Previews an asset on the meshes named by the scene description, rebuilding whenever the asset is compiled.
// Assets the asset factory cannot run show their meshes un-animated.
class FUAFViewportControllerBase : public Workspace::IWorkspaceViewportController
{
public:
	UE_API virtual ~FUAFViewportControllerBase() override;

	UE_API virtual void OnEnter(const FViewportContext& InViewportContext) override;
	UE_API virtual void OnExit(FAdvancedPreviewScene* InPreviewScene) override;

protected:
	// False leaves the meshes un-animated
	UE_API virtual bool CanRunAsset(const UObject* InAsset) const;

	// Override to supply a representation the asset factory does not produce; false leaves the mesh un-animated
	UE_API virtual bool ApplyAsset(UUAFComponent* InComponent, UObject* InAsset) const;

	// Destroys the preview and builds it again at once, which spawns the preview actors.
	// An open transaction does not record the preview, so an undo does not restore an old preview actor.
	// Call it after a change to what ApplyAsset produces, when no compile announces the change.
	// Call it only between OnEnter and OnExit.
	// Outside them, it logs a warning and builds nothing.
	// Do not call it during a compile.
	// A compile destroys the preview when the compile starts, and rebuilds the preview when the compile finishes.
	UE_API void RebuildPreview();

	// Returns the asset that the preview shows, or null outside OnEnter and OnExit.
	const UObject* GetPreviewedAsset() const
	{
		return WeakPreviewedAsset.Get();
	}

private:
	void BuildPreview();
	void DestroyPreview(FAdvancedPreviewScene* InPreviewScene);
	void AddMeshToPreview(UObject* InAsset, USkeletalMesh* InSkeletalMesh, bool bInRunAsset);
	void StopListeningForChanges();

	TWeakObjectPtr<UObject> WeakPreviewedAsset;
	TWeakObjectPtr<UUAFViewportSceneDescription> WeakSceneDescription;
	TWeakPtr<Workspace::IWorkspaceEditor> WeakWorkspaceEditor;
	FAdvancedPreviewScene* PreviewScene = nullptr;
	FDelegateHandle CompileJobStartedHandle;
	FDelegateHandle CompileJobBatchFinishedHandle;
	FDelegateHandle AssetCompiledHandle;

	TArray<TWeakObjectPtr<AActor>> PreviewActors;
	TArray<TWeakObjectPtr<UUAFComponent>> PreviewComponents;
};

}

#undef UE_API
