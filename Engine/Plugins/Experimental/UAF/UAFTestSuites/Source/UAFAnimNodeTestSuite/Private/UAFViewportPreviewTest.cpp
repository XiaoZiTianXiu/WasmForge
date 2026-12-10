// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AdvancedPreviewScene.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor/Transactor.h"
#include "Engine/Level.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/Viewport/UAFAnimNodeViewportController.h"
#include "UAF/Viewport/ViewportSceneDescription.h"
#include "UAFAnimTreeTestHelpers.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"

// Tests the Workspace preview of an asset in the editor.
namespace UE::UAF::AnimNode::Tests::ViewportPreview
{
	// A unity build merges the test files of this suite into one translation unit.
	// So the helpers live in their own namespace, and use names that the sibling files do not use.

	// Exposes RebuildPreview, which a compile calls when it finishes.
	class FPreviewTestViewportController : public AnimNodeEditor::FUAFAnimNodeViewportController
	{
	public:
		using AnimNodeEditor::FUAFAnimNodeViewportController::RebuildPreview;
	};

	// Counts the live actors that show the mesh in the world.
	// The count reads the objects of the level, because an undo can restore an actor that the actor list of the level does not hold.
	static int32 CountPreviewActors(const UWorld& InWorld, const USkeletalMesh& InMesh)
	{
		int32 Count = 0;
		ForEachObjectWithOuter(InWorld.PersistentLevel, [&Count, &InMesh](UObject* Object)
			{
				const AActor* Actor = Cast<AActor>(Object);
				const USkeletalMeshComponent* MeshComponent = Actor != nullptr ? Cast<USkeletalMeshComponent>(Actor->GetRootComponent()) : nullptr;
				if (IsValid(Actor) && MeshComponent != nullptr && MeshComponent->GetSkeletalMeshAsset() == &InMesh)
				{
					++Count;
				}
			}, EGetObjectsFlags::None);

		return Count;
	}

	// Counts the actors of the world, live or destroyed, that the transaction records.
	static int32 CountRecordedActors(const FTransaction& InTransaction, const UWorld& InWorld)
	{
		int32 Count = 0;
		ForEachObjectWithOuter(InWorld.PersistentLevel, [&Count, &InTransaction](UObject* Object)
			{
				if (Object->IsA<AActor>() && InTransaction.ContainsObject(Object))
				{
					++Count;
				}
			}, EGetObjectsFlags::None);

		return Count;
	}

	// Undoes the transaction when it was last done, and redoes it when it was last undone.
	static void ApplyTransaction(FTransaction& InTransaction)
	{
		TGuardValue<bool> TransactingGuard(GIsTransacting, true);
		InTransaction.BeginOperation();
		InTransaction.Apply();
		InTransaction.EndOperation();
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FViewportPreview_UndoAndRedoOfAnEditLeaveOnePreviewActor, "Animation.AnimNext.Editor.Viewport.Preview.UndoAndRedoOfAnEditLeaveOnePreviewActor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FViewportPreview_UndoAndRedoOfAnEditLeaveOnePreviewActor::RunTest(const FString& InParameters)
	{
		USkeletalMesh* PreviewMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		if (!TestNotNull(TEXT("The engine has the preview mesh"), PreviewMesh))
		{
			return false;
		}

		// The tree stands in for the asset that a graph edit changes, so the tree is transactional as an asset is.
		UUAFAnimTree* PreviewedTree = ::UE::UAF::Tests::MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier);
		PreviewedTree->SetFlags(RF_Transactional);

		UUAFViewportSceneDescription* SceneDescription = NewObject<UUAFViewportSceneDescription>(GetTransientPackage(), NAME_None, RF_Transient);
		SceneDescription->SkeletalMesh = PreviewMesh;

		// The Workspace editor uses the default construction values, which make the preview world transactional.
		FAdvancedPreviewScene PreviewScene{FPreviewScene::ConstructionValues()};
		const UWorld* PreviewWorld = PreviewScene.GetWorld();
		if (!TestNotNull(TEXT("The preview scene has a world"), PreviewWorld))
		{
			return false;
		}

		UE::Workspace::IWorkspaceViewportController::FViewportContext Context;
		Context.PreviewScene = &PreviewScene;
		Context.OutlinerObject = PreviewedTree;
		Context.SceneDescription = SceneDescription;

		FPreviewTestViewportController Controller;
		Controller.OnEnter(Context);
		ON_SCOPE_EXIT
		{
			Controller.OnExit(&PreviewScene);
		};

		if (!TestEqual(TEXT("OnEnter builds one preview actor"), CountPreviewActors(*PreviewWorld, *PreviewMesh), 1))
		{
			return false;
		}

		// The transaction of the test stays out of the undo history of the editor.
		TGuardValue<ITransaction*> UndoGuard(GUndo, nullptr);

		// A graph edit compiles the asset inside the transaction of the edit, and the compile rebuilds the preview.
		FTransaction Edit(TEXT("UAFViewportPreviewTest"), FText::FromString(TEXT("Edit the previewed asset")), true);
		Edit.BeginOperation();
		{
			TGuardValue<ITransaction*> RecordingGuard(GUndo, &Edit);
			PreviewedTree->Modify();
			Controller.RebuildPreview();
		}
		Edit.Finalize();
		Edit.EndOperation();

		TestTrue(TEXT("The edit records the previewed asset"), Edit.ContainsObject(PreviewedTree));
		TestFalse(TEXT("The edit does not record the preview level"), Edit.ContainsObject(PreviewWorld->PersistentLevel));
		TestEqual(TEXT("The edit records no preview actor"), CountRecordedActors(Edit, *PreviewWorld), 0);

		// After an undo or a redo, the asset compiles again, and the compile rebuilds the preview.
		ApplyTransaction(Edit);
		Controller.RebuildPreview();
		TestEqual(TEXT("After the undo, one preview actor shows the mesh"), CountPreviewActors(*PreviewWorld, *PreviewMesh), 1);

		ApplyTransaction(Edit);
		Controller.RebuildPreview();
		TestEqual(TEXT("After the redo, one preview actor shows the mesh"), CountPreviewActors(*PreviewWorld, *PreviewMesh), 1);

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
