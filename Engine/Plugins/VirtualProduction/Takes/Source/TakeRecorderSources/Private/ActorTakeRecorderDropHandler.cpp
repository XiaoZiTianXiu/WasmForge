// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorTakeRecorderDropHandler.h"

#if WITH_EDITOR
#include "DragAndDrop/ActorDragDropOp.h"
#include "DragAndDrop/CompositeDragDropOp.h"
#include "DragAndDrop/FolderDragDropOp.h"
#include "Editor.h"
#include "EditorActorFolders.h"
#endif // WITH_EDITOR

#include "Containers/Set.h"
#include "GameFramework/Actor.h"
#include "TakeRecorderActorSource.h"
#include "TakeRecorderSourceHelpers.h"
#include "TakeRecorderSources.h"
#include "TakeRecorderSourcesUtils.h"
#include "UObject/Package.h"

namespace UE::TakeRecorderSources
{
void FActorTakeRecorderDropHandler::HandleOperation(TSharedPtr<FDragDropOperation> InOperation, UTakeRecorderSources* Sources)
{
	TArray<AActor*> ActorsToAdd = GetValidDropActors(InOperation, Sources);
	TakeRecorderSourceHelpers::AddActorSources(Sources, ActorsToAdd);
}

bool FActorTakeRecorderDropHandler::CanHandleOperation(TSharedPtr<FDragDropOperation> InOperation, UTakeRecorderSources* Sources)
{
#if WITH_EDITOR
	bool bCanHandle = false;
	if (InOperation)
	{		
		TSharedPtr<FActorDragDropOp>  ActorDrag = nullptr;
		TSharedPtr<FFolderDragDropOp> FolderDrag = nullptr;

		if (!InOperation.IsValid())
		{
			return false;
		}
		if (InOperation->IsOfType<FActorDragDropOp>())
		{
			ActorDrag = StaticCastSharedPtr<FActorDragDropOp>(InOperation);
		}
		else if (InOperation->IsOfType<FFolderDragDropOp>())
		{
			FolderDrag = StaticCastSharedPtr<FFolderDragDropOp>(InOperation);
		}
		else if (InOperation->IsOfType<FCompositeDragDropOp>())
		{
			if (const TSharedPtr<FCompositeDragDropOp> CompositeDrag = StaticCastSharedPtr<FCompositeDragDropOp>(InOperation))
			{
				ActorDrag = CompositeDrag->GetSubOp<FActorDragDropOp>();
				FolderDrag = CompositeDrag->GetSubOp<FFolderDragDropOp>();
			}
		}

		if (ActorDrag)
		{
			for (TWeakObjectPtr<AActor> WeakActor : ActorDrag->Actors)
			{
				if (AActor* Actor = WeakActor.Get())
				{
					if (TakeRecorderSourcesUtils::IsActorRecordable(Actor))
					{
						bCanHandle = true;
						break;
					}
				}
			}
		}

		if (FolderDrag && !bCanHandle)
		{
			TArray<AActor*> FolderActors;
			FActorFolders::GetActorsFromFolders(*GWorld, FolderDrag->Folders, FolderActors);

			for (AActor* ActorInFolder : FolderActors)
			{
				if (TakeRecorderSourcesUtils::IsActorRecordable(ActorInFolder))
				{
					bCanHandle = true;
					break;
				}
			}
		}
	}

	return bCanHandle;
#else // WITH_EDITOR
	return false;
#endif // WITH_EDITOR
}

TArray<AActor*> FActorTakeRecorderDropHandler::GetValidDropActors(TSharedPtr<FDragDropOperation> InOperation, UTakeRecorderSources* Sources)
{
#if WITH_EDITOR
	TSharedPtr<FActorDragDropOp>  ActorDrag = nullptr;
	TSharedPtr<FFolderDragDropOp> FolderDrag = nullptr;

	if (!InOperation.IsValid())
	{
		return TArray<AActor*>();
	}
	if (InOperation->IsOfType<FActorDragDropOp>())
	{
		ActorDrag = StaticCastSharedPtr<FActorDragDropOp>(InOperation);
	}
	else if (InOperation->IsOfType<FFolderDragDropOp>())
	{
		FolderDrag = StaticCastSharedPtr<FFolderDragDropOp>(InOperation);
	}
	else if (InOperation->IsOfType<FCompositeDragDropOp>())
	{
		if (const TSharedPtr<FCompositeDragDropOp> CompositeOp = StaticCastSharedPtr<FCompositeDragDropOp>(InOperation))
		{
			ActorDrag = CompositeOp->GetSubOp<FActorDragDropOp>();
			FolderDrag = CompositeOp->GetSubOp<FFolderDragDropOp>();
		}
	}

	TArray<AActor*> DraggedActors;

	// Tracks actors already in DraggedActors so duplicates are rejected in O(1) while preserving drop order
	TSet<AActor*> UniqueDraggedActors;

	auto AddDraggedActor = [&DraggedActors, &UniqueDraggedActors](AActor* InActor)
	{
		bool bIsAlreadyInSet = false;
		UniqueDraggedActors.Add(InActor, &bIsAlreadyInSet);
		if (!bIsAlreadyInSet)
		{
			DraggedActors.Add(InActor);
		}
	};

	if (ActorDrag)
	{
		DraggedActors.Reserve(ActorDrag->Actors.Num());
		UniqueDraggedActors.Reserve(ActorDrag->Actors.Num());
		for (TWeakObjectPtr<AActor> WeakActor : ActorDrag->Actors)
		{
			if (AActor* Actor = WeakActor.Get())
			{
				if (TakeRecorderSourcesUtils::IsActorRecordable(Actor))
				{
					AddDraggedActor(Actor);
				}
			}
		}
	}

	if (FolderDrag)
	{
		TArray<AActor*> FolderActors;
		FActorFolders::GetActorsFromFolders(*GWorld, FolderDrag->Folders, FolderActors);

		for (AActor* ActorInFolder : FolderActors)
		{
			if (TakeRecorderSourcesUtils::IsActorRecordable(ActorInFolder))
			{
				AddDraggedActor(ActorInFolder);
			}
		}
	}

	if (Sources == nullptr || DraggedActors.IsEmpty())
	{
		return DraggedActors;
	}

	// Gather the actors already recorded by a source once, so each dragged actor below is an O(1) lookup.
	// The matching rules mirror TakeRecorderSourceHelpers::FindMatchingSourceForActor and must be kept in sync with it.
	TSet<const AActor*> ExistingActors;
	for (UTakeRecorderSource* Source : Sources->GetSources())
	{
		const UTakeRecorderActorSource* ActorSource = Cast<UTakeRecorderActorSource>(Source);
		if (const AActor* ExistingActor = ActorSource ? ActorSource->Target.Get() : nullptr)
		{
			ExistingActors.Add(ExistingActor);
		}
	}

	if (ExistingActors.IsEmpty())
	{
		return DraggedActors;
	}

	// Remove any actors that are already added as a source, matching either the actor itself or its editor/PIE counterpart
	DraggedActors.RemoveAll([&ExistingActors](AActor* InActor)
	{
		if (ExistingActors.Contains(InActor))
		{
			return true;
		}

		const bool bIsPIEActor = InActor->GetOutermost()->HasAnyPackageFlags(PKG_PlayInEditor);
		const AActor* CounterpartActor = bIsPIEActor
			? EditorUtilities::GetEditorWorldCounterpartActor(InActor)
			: EditorUtilities::GetSimWorldCounterpartActor(InActor);

		return CounterpartActor != nullptr && ExistingActors.Contains(CounterpartActor);
	});

	return DraggedActors;
#else // WITH_EDITOR
	return TArray<AActor*>();
#endif // WITH_EDITOR
}
}