// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Viewport/UAFViewportControllerBase.h"

#include "AdvancedPreviewScene.h"
#include "AnimNextRigVMAsset.h"
#include "EngineLogs.h"
#include "IAssetCompilationHandler.h"
#include "UAFCompilationScope.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CoreGlobals.h"
#include "Engine/PreviewMeshCollection.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Templates/UnrealTemplate.h"
#include "UAF/UAFAssetData.h"
#include "UAF/UAFAssetFactory.h"
#include "UAF/Viewport/ViewportSceneDescription.h"

namespace UE::UAF::Editor
{

FUAFViewportControllerBase::~FUAFViewportControllerBase()
{
	// Editor teardown destroys this without calling OnExit
	StopListeningForChanges();
}

void FUAFViewportControllerBase::OnEnter(const FViewportContext& InViewportContext)
{
	PreviewScene = InViewportContext.PreviewScene;
	WeakPreviewedAsset = InViewportContext.OutlinerObject;
	WeakSceneDescription = Cast<UUAFViewportSceneDescription>(InViewportContext.SceneDescription);
	WeakWorkspaceEditor = InViewportContext.WorkspaceEditor;

	// Nothing to rebuild for an asset that cannot run
	const UObject* Asset = WeakPreviewedAsset.Get();
	if (Asset && CanRunAsset(Asset))
	{
		// Any asset, not only the previewed one: a referenced asset's compile reshapes a layout the running instance indexes into
		CompileJobStartedHandle = UUAFRigVMAsset::OnCompileJobStarted().AddLambda([this](UUAFRigVMAsset*)
			{
				DestroyPreview(PreviewScene);
			});

		// Any finished job: editing a referenced asset changes what the preview runs
		CompileJobBatchFinishedHandle = UncookedOnly::Compilation::OnCompileJobBatchFinished().AddLambda([this](TConstArrayView<UncookedOnly::Compilation::FCompileJobResult>)
			{
				RebuildPreview();
			});

		// Assets that compile outside that machinery announce it themselves
		AssetCompiledHandle = IAssetCompilationHandler::OnAssetCompiled().AddLambda([this](TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, UObject*)
			{
				// A compile in another workspace must not restart this preview
				if (InWorkspaceEditor == WeakWorkspaceEditor.Pin())
				{
					RebuildPreview();
				}
			});
	}

	BuildPreview();
}

void FUAFViewportControllerBase::OnExit(FAdvancedPreviewScene* InPreviewScene)
{
	StopListeningForChanges();
	DestroyPreview(InPreviewScene);

	WeakPreviewedAsset.Reset();
	WeakSceneDescription.Reset();
	WeakWorkspaceEditor.Reset();
	PreviewScene = nullptr;
}

void FUAFViewportControllerBase::RebuildPreview()
{
	DestroyPreview(PreviewScene);
	BuildPreview();
}

void FUAFViewportControllerBase::StopListeningForChanges()
{
	if (CompileJobStartedHandle.IsValid())
	{
		UUAFRigVMAsset::OnCompileJobStarted().Remove(CompileJobStartedHandle);
		CompileJobStartedHandle.Reset();
	}

	if (CompileJobBatchFinishedHandle.IsValid())
	{
		UncookedOnly::Compilation::OnCompileJobBatchFinished().Remove(CompileJobBatchFinishedHandle);
		CompileJobBatchFinishedHandle.Reset();
	}

	if (AssetCompiledHandle.IsValid())
	{
		IAssetCompilationHandler::OnAssetCompiled().Remove(AssetCompiledHandle);
		AssetCompiledHandle.Reset();
	}
}

void FUAFViewportControllerBase::BuildPreview()
{
	// A compile can run inside the transaction of a graph edit, and the compile rebuilds the preview.
	// If the transaction records the preview, an undo restores an old preview actor next to the current one.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);

	UObject* Asset = WeakPreviewedAsset.Get();
	if (!Asset)
	{
		UE_LOGF(LogAnimation, Warning, "Workspace Preview: No asset to preview");
		return;
	}

	const UUAFViewportSceneDescription* SceneDescription = WeakSceneDescription.Get();
	if (!SceneDescription)
	{
		UE_LOGF(LogAnimation, Warning, "Workspace Preview: Scene description is missing or of an unexpected type");
		return;
	}

	// Probed first: the factory ensures on an unrunnable asset
	const bool bRunAsset = CanRunAsset(Asset);
	if (!bRunAsset)
	{
		UE_LOGF(LogAnimation, Warning, "Workspace Preview: %ls has no runnable representation, showing meshes only", *GetNameSafe(Asset));
	}

	if (SceneDescription->SkeletalMesh)
	{
		AddMeshToPreview(Asset, SceneDescription->SkeletalMesh, bRunAsset);
	}

	if (SceneDescription->AdditionalMeshes)
	{
		for (int32 MeshIndex = 0; MeshIndex < SceneDescription->AdditionalMeshes->SkeletalMeshes.Num(); ++MeshIndex)
		{
			const TSoftObjectPtr<USkeletalMesh> SkelMeshSoftPtr = SceneDescription->AdditionalMeshes->SkeletalMeshes[MeshIndex].SkeletalMesh;

			if (!SkelMeshSoftPtr.IsNull())
			{
				if (USkeletalMesh* SkeletalMesh = SkelMeshSoftPtr.LoadSynchronous())
				{
					AddMeshToPreview(Asset, SkeletalMesh, bRunAsset);
				}
			}
		}
	}
}

bool FUAFViewportControllerBase::CanRunAsset(const UObject* InAsset) const
{
	return FAssetDataFactory::IsAssetRegistered(InAsset->GetClass());
}

bool FUAFViewportControllerBase::ApplyAsset(UUAFComponent* InComponent, UObject* InAsset) const
{
	TInstancedStruct<FUAFSystemFactoryAsset> AssetData = FAssetDataFactory::CreateUAFAssetDataFromObject<FUAFSystemFactoryAsset>(InAsset);
	if (!AssetData.IsValid())
	{
		return false;
	}

	InComponent->SetAsset(MoveTemp(AssetData));
	return true;
}

void FUAFViewportControllerBase::AddMeshToPreview(UObject* InAsset, USkeletalMesh* InSkeletalMesh, bool bInRunAsset)
{
	if (!PreviewScene || !InSkeletalMesh)
	{
		return;
	}

	const TObjectPtr<UWorld> PreviewWorld = PreviewScene->GetWorld();
	if (!PreviewWorld)
	{
		return;
	}

	// Not transactional, so that no later transaction records the preview actor either
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags = RF_Transient;

	AActor* PreviewActor = PreviewWorld->SpawnActor<AActor>(AActor::StaticClass(), SpawnParameters);
	if (!PreviewActor)
	{
		UE_LOGF(LogAnimation, Warning, "Workspace Preview: Failed to spawn preview actor");
		return;
	}

	PreviewActors.Add(PreviewActor);

	if (USkeletalMeshComponent* SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(PreviewActor))
	{
		SkeletalMeshComponent->SetEnableAnimation(false);
		PreviewScene->AddComponent(SkeletalMeshComponent, FTransform::Identity);

		PreviewActor->SetRootComponent(SkeletalMeshComponent);
		SkeletalMeshComponent->SetSkeletalMesh(InSkeletalMesh);
	}
	else
	{
		UE_LOGF(LogAnimation, Warning, "Workspace Preview: Failed to create a valid skeletal mesh component");
	}

	if (!bInRunAsset)
	{
		return;
	}

	if (UUAFComponent* UAFComponent = NewObject<UUAFComponent>(PreviewActor))
	{
		PreviewActor->AddInstanceComponent(UAFComponent);

		if (ApplyAsset(UAFComponent, InAsset))
		{
			UAFComponent->RegisterComponent();
			UAFComponent->InitializeComponent();

			PreviewComponents.Add(UAFComponent);
		}
		else
		{
			PreviewActor->RemoveInstanceComponent(UAFComponent);
			UE_LOGF(LogAnimation, Warning, "Workspace Preview: Could not build a runnable representation of %ls", *GetNameSafe(InAsset));
		}
	}
	else
	{
		UE_LOGF(LogAnimation, Warning, "Workspace Preview: Failed to create a valid UAF component");
	}
}

void FUAFViewportControllerBase::DestroyPreview(FAdvancedPreviewScene* InPreviewScene)
{
	// A compile that starts inside the transaction of a graph edit destroys the preview.
	// If the transaction records the destroy, an undo restores the destroyed preview actor.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);

	for (const TWeakObjectPtr<UUAFComponent>& WeakPreviewComponent : PreviewComponents)
	{
		UUAFComponent* PreviewComponent = WeakPreviewComponent.Get();
		if (PreviewComponent && PreviewComponent->IsRegistered())
		{
			PreviewComponent->UnregisterComponent();
		}
	}

	PreviewComponents.Empty();

	for (const TWeakObjectPtr<AActor>& WeakPreviewActor : PreviewActors)
	{
		if (AActor* PreviewActor = WeakPreviewActor.Get())
		{
			if (InPreviewScene && PreviewActor->GetRootComponent())
			{
				InPreviewScene->RemoveComponent(PreviewActor->GetRootComponent());
			}

			PreviewActor->Destroy();
		}
	}

	PreviewActors.Empty();
}

}
