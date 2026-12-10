// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Sets/SetCollectionEditor.h"

#include "DragAndDrop/DecoratedDragDropOp.h"
#include "UAF/AbstractSkeleton/Sets/SSetCollection.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::FSetCollectionEditorToolkit"

namespace UE::UAF::Editor
{
	void FSetCollectionEditorToolkit::InitEditor(TNonNullPtr<UAbstractSkeletonSetCollection> InSetCollection)
	{
		SetCollection = InSetCollection.Get();

		const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("AbstractSkeletonSetCollectionEditorToolkit")
			->AddArea
			(
				FTabManager::NewPrimaryArea()->SetOrientation(Orient_Horizontal)
				->Split
				(
					FTabManager::NewStack()
					->SetHideTabWell(true)
					->AddTab("AbstractSkeletonSetCollection_SetTab", ETabState::OpenedTab)
				)
			);

		InitAssetEditor(EToolkitMode::Standalone, {}, "AbstractSkeletonSetCollectionEditorToolkit", Layout, true, true, InSetCollection.Get());
	}

	void FSetCollectionEditorToolkit::RegisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
	{
		FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

		WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("AbstractSkeletonSetCollectionEditor", "Abstract Skeleton Set Editor"));
		
		InTabManager->RegisterTabSpawner("AbstractSkeletonSetCollection_SetTab", FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				return SNew(SDockTab)
					.CanEverClose(false)
					[
						SNew(SSetCollection, SetCollection)
					];
			}))
			.SetDisplayName(LOCTEXT("SetTab_DisplayName", "Abstract Skeleton Set"))
			.SetGroup(WorkspaceMenuCategory.ToSharedRef());
	}

	void FSetCollectionEditorToolkit::UnregisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
	{
		FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
		InTabManager->UnregisterTabSpawner("AbstractSkeletonSetCollection_SetTab");
	}	
}

#undef LOCTEXT_NAMESPACE