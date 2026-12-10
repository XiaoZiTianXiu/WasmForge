// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationTargetTracking.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationOps.h"
#include "UnrealCanvasSpatialAnnotationRegistry.h"

#include "Bindings/MovieSceneSpawnableBinding.h"
#include "Components/PrimitiveComponent.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/UnrealEdEngine.h"
#include "EditorLevelUtils.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "LevelEditorSequencerIntegration.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSpawnable.h"
#include "MovieSceneSpawnableAnnotation.h"
#include "ScopedTransaction.h"
#include "Templates/Tuple.h"
#include "UnrealEdGlobals.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasSpatialAnnotationTargetTracking"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasAnnotationTracking, Log, All);

namespace UnrealCanvasSpatialAnnotation
{
	namespace
	{
		// The engine stamps copy-paste ids from 0 up, and only for Move To Level, so this range is ours alone.
		constexpr uint32 FirstCopyPasteId = 0x40000000u;
		constexpr uint32 LastCopyPasteId = 0x7FFFFFFFu;

		/** Indicates whether Id is in the range of copy-paste ids this class stamps. */
		bool IsOurCopyPasteId(uint32 Id)
		{
			return Id >= FirstCopyPasteId && Id <= LastCopyPasteId;
		}

		/** Indicates whether Object belongs to the editor world. */
		bool IsInEditorWorld(const UObject* Object)
		{
			const UWorld* EditorWorld = GetEditorWorld();
			return Object && EditorWorld && Object->GetWorld() == EditorWorld;
		}
	}

	void FTargetTracking::Register()
	{
		// A random start, so ids in text copied from another editor rarely match the ids of this one.
		NextCopyPasteId = FirstCopyPasteId + FGuid::NewGuid().A % (LastCopyPasteId - FirstCopyPasteId + 1);

		FEditorDelegates::OnEditCopyActorsBegin.AddRaw(this, &FTargetTracking::HandleCopyBegin);
		FEditorDelegates::OnEditCopyActorsEnd.AddRaw(this, &FTargetTracking::ResetStampedSources);

		FEditorDelegates::OnEditCutActorsBegin.AddRaw(this, &FTargetTracking::HandleCutBegin);
		FEditorDelegates::OnEditCutActorsEnd.AddRaw(this, &FTargetTracking::HandleCutEnd);

		FEditorDelegates::OnDuplicateActorsBegin.AddRaw(this, &FTargetTracking::HandleDuplicateBegin);
		FEditorDelegates::OnDuplicateActorsEnd.AddRaw(this, &FTargetTracking::FinishCopies);

		FEditorDelegates::OnEditPasteActorsEnd.AddRaw(this, &FTargetTracking::FinishCopies);

		FEditorDelegates::OnDeleteActorsBegin.AddRaw(this, &FTargetTracking::HandleDeleteBegin);
		FEditorDelegates::OnDeleteActorsEnd.AddRaw(this, &FTargetTracking::HandleDeleteEnd);

		if (GEngine)
		{
			GEngine->OnLevelActorAdded().AddRaw(this, &FTargetTracking::HandleActorAdded);
			GEngine->OnLevelActorDeleted().AddRaw(this, &FTargetTracking::HandleActorDeleted);
		}
	
		UEditorLevelUtils::OnMoveActorsToLevelEvent.AddRaw(this, &FTargetTracking::HandleMoveActorsToLevel);
		if (GUnrealEd)
		{
			GUnrealEd->OnPasteActorsEnd().AddRaw(this, &FTargetTracking::HandlePasteActorsEnd);
		}

		FCoreUObjectDelegates::OnObjectRenamed.AddRaw(this, &FTargetTracking::HandleObjectRenamed);
	}

	void FTargetTracking::Unregister()
	{
		FEditorDelegates::OnEditCopyActorsBegin.RemoveAll(this);
		FEditorDelegates::OnEditCopyActorsEnd.RemoveAll(this);
		FEditorDelegates::OnEditCutActorsBegin.RemoveAll(this);
		FEditorDelegates::OnEditCutActorsEnd.RemoveAll(this);
		FEditorDelegates::OnDuplicateActorsBegin.RemoveAll(this);
		FEditorDelegates::OnDuplicateActorsEnd.RemoveAll(this);
		FEditorDelegates::OnEditPasteActorsEnd.RemoveAll(this);
		FEditorDelegates::OnDeleteActorsBegin.RemoveAll(this);
		FEditorDelegates::OnDeleteActorsEnd.RemoveAll(this);

		if (GEngine)
		{
			GEngine->OnLevelActorAdded().RemoveAll(this);
			GEngine->OnLevelActorDeleted().RemoveAll(this);
		}
	
		UEditorLevelUtils::OnMoveActorsToLevelEvent.RemoveAll(this);
		if (GUnrealEd)
		{
			GUnrealEd->OnPasteActorsEnd().RemoveAll(this);
		}
	
		FCoreUObjectDelegates::OnObjectRenamed.RemoveAll(this);

		// With no stamped targets, this only clears the ids on added actors and sources.
		// A stamp left on an actor would trip Move To Level's own check.
		StampedTargets.Reset();
		FinishCopies();
		PendingMoves.Reset();
		DeleteDepth = 0;
	}

	void FTargetTracking::Tick()
	{
		// A delete still open here returned before its End event.
		DeleteDepth = 0;

		// Some paste paths run without the Begin and End events, and the actors they create still carry our ids.
		FinishCopies();

		for (const FPendingMove& Move : PendingMoves)
		{
			UE_LOGF(LogUnrealCanvasAnnotationTracking, Warning, "The annotations on '%ls' did not follow it to its new level.", *Move.SourceName.ToString());
		}
		PendingMoves.Reset();
	}

	FTargetTracking::FSnapshot FTargetTracking::MakeSnapshot(UUnrealCanvasSpatialAnnotationComponent* Annotation)
	{
		FSnapshot Snapshot;
		Snapshot.ComponentName = Annotation->GetResolvedTargetComponentName();
		Snapshot.Prompt = Annotation->Prompt;
		Snapshot.Group = Annotation->Group;
		Snapshot.FillOpacity = Annotation->FillOpacity;
		Snapshot.DepthMode = Annotation->DepthMode;
		Snapshot.bShowLabel = Annotation->bShowLabel;
		Snapshot.bPersisted = !IsAnnotationTransient(Annotation);
		return Snapshot;
	}

	TArray<FTargetTracking::FSnapshot> FTargetTracking::TakeSnapshots(const AActor* Target)
	{
		TArray<FSnapshot> Snapshots;

		TArray<UUnrealCanvasSpatialAnnotationComponent*> Annotations;
		FindAnnotationsTargeting(Target ? Target->GetWorld() : nullptr, Target, Annotations);

		for (UUnrealCanvasSpatialAnnotationComponent* Annotation : Annotations)
		{
			Snapshots.Add(MakeSnapshot(Annotation));
		}

		return Snapshots;
	}

	void FTargetTracking::RecreateAnnotations(AActor* NewTarget, TConstArrayView<FSnapshot> Snapshots)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> Existing;
		FindAnnotationsTargeting(NewTarget->GetWorld(), NewTarget, Existing);

		for (const FSnapshot& Snapshot : Snapshots)
		{
			const bool bAlreadyAnnotated = Existing.ContainsByPredicate([&Snapshot](UUnrealCanvasSpatialAnnotationComponent* Annotation)
			{
				return Annotation->GetResolvedTargetComponentName() == Snapshot.ComponentName;
			});

			if (bAlreadyAnnotated)
			{
				continue;
			}

			const bool bPersist = Snapshot.bPersisted && !NewTarget->HasAnyFlags(RF_Transient);

			UUnrealCanvasSpatialAnnotationComponent* Annotation = SpawnTargetAnnotation(NewTarget, Snapshot.ComponentName, bPersist);
			if (!Annotation)
			{
				continue;
			}

			Annotation->Prompt = Snapshot.Prompt;
			Annotation->Group = Snapshot.Group;
			Annotation->ApplyGroupColor();
			Annotation->FillOpacity = Snapshot.FillOpacity;
			Annotation->DepthMode = Snapshot.DepthMode;
			Annotation->bShowLabel = Snapshot.bShowLabel;
		}
	}

	void FTargetTracking::HandleCopyBegin()
	{
		StampedTargets.Reset();
		StampTargets();
	}

	void FTargetTracking::HandleCutBegin()
	{
		HandleCopyBegin();
		++DeleteDepth;
	}

	void FTargetTracking::HandleCutEnd()
	{
		DeleteDepth = FMath::Max(0, DeleteDepth - 1);
		ResetStampedSources();
	}

	void FTargetTracking::HandleDuplicateBegin()
	{
		DuplicateIds = StampTargets();
	}

	void FTargetTracking::HandleDeleteBegin()
	{
		++DeleteDepth;
	}

	void FTargetTracking::HandleDeleteEnd()
	{
		DeleteDepth = FMath::Max(0, DeleteDepth - 1);
	}

	void FTargetTracking::HandleActorAdded(AActor* Actor)
	{
		// A paste sets CopyPasteId after the spawn, so it is read later, in FinishCopies.
		// Copy and paste skip target annotation actors, and a copied region needs nothing from this class.
		if (IsInEditorWorld(Actor) && !IsAnnotationActor(Actor))
		{
			AddedActors.Add(Actor);
		}
	}

	void FTargetTracking::HandleActorDeleted(AActor* Actor)
	{
		if (GIsTransacting || !IsInEditorWorld(Actor) || IsAnnotationActor(Actor))
		{
			return;
		}

		TArray<UUnrealCanvasSpatialAnnotationComponent*> Annotations;
		FindAnnotationsTargeting(Actor->GetWorld(), Actor, Annotations);
		if (Annotations.IsEmpty())
		{
			return;
		}

		// Only a delete or cut the user asked for removes the annotations.
		if (DeleteDepth > 0)
		{
			for (UUnrealCanvasSpatialAnnotationComponent* Annotation : Annotations)
			{
				// The delete's transaction is still open, so undo brings the annotation back with its target.
				RemoveAnnotation(Annotation);
			}
			return;
		}

		// Level unload, map change, PIE, garbage collection, Sequencer and Blueprint compiles destroy actors outside these events,
		// and those targets keep their annotations. Converting a binding between spawnable and possessable runs in a transaction,
		// which these do not.
		if (!GUndo)
		{
			return;
		}
		if (FMovieSceneSpawnableAnnotation::Find(Actor).IsSet())
		{
			FollowConvertedPossessable(*Actor, Annotations);
		}
		else
		{
			FollowConvertedSpawnable(*Actor, Annotations);
		}
	}

	void FTargetTracking::HandleMoveActorsToLevel(const TArray<AActor*>& ActorsToMove, const ULevel* DestLevel)
	{
		for (AActor* Actor : ActorsToMove)
		{
			// Move To Level stamps only the actors it really moves.
			if (!IsInEditorWorld(Actor) || IsAnnotationActor(Actor) || Actor->GetLevel() == DestLevel
				|| Actor->CopyPasteId == INDEX_NONE || IsOurCopyPasteId(Actor->CopyPasteId))
			{
				continue;
			}

			FPendingMove Move;
			Move.Snapshots = TakeSnapshots(Actor);
			if (Move.Snapshots.IsEmpty())
			{
				continue;
			}

			Move.SourceName = Actor->GetFName();
			Move.EngineCopyPasteId = Actor->CopyPasteId;
			Move.DestinationLevel = DestLevel;

			TArray<UUnrealCanvasSpatialAnnotationComponent*> OldAnnotations;
			FindAnnotationsTargeting(Actor->GetWorld(), Actor, OldAnnotations);

			for (UUnrealCanvasSpatialAnnotationComponent* OldAnnotation : OldAnnotations)
			{
				// Puts back the target's own custom depth before the move copies it, so the moved actor gets that and not the mark.
				OldAnnotation->RestoreTargetMarking();
			}

			Move.OldAnnotations.Append(OldAnnotations);
			PendingMoves.Add(MoveTemp(Move));
		}
	}

	void FTargetTracking::HandlePasteActorsEnd(const TArray<AActor*>& PastedActors)
	{
		if (PendingMoves.IsEmpty())
		{
			return;
		}

		// The paste gives the moved actor a new name, so it is matched by the copy-paste id it keeps until the move ends.
		TOptional<FScopedTransaction> Transaction;
		for (AActor* Actor : PastedActors)
		{
			if (!IsValid(Actor) || IsAnnotationActor(Actor) || Actor->CopyPasteId == INDEX_NONE)
			{
				continue;
			}

			const int32 MoveIndex = PendingMoves.IndexOfByPredicate([Actor](const FPendingMove& Move)
			{
				return Move.EngineCopyPasteId == Actor->CopyPasteId && Move.DestinationLevel.Get() == Actor->GetLevel();
			});
			if (MoveIndex == INDEX_NONE)
			{
				continue;
			}

			if (!Transaction.IsSet())
			{
				// Joins the Move To Level transaction, so undo puts the annotations back in the source level.
				Transaction.Emplace(LOCTEXT("MoveAnnotationsTx", "Move Unreal Canvas Annotations"));
			}

			const FPendingMove& Move = PendingMoves[MoveIndex];
			RecreateAnnotations(Actor, Move.Snapshots);
			for (const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& OldAnnotation : Move.OldAnnotations)
			{
				RemoveAnnotation(OldAnnotation.Get());
			}
			PendingMoves.RemoveAtSwap(MoveIndex);
		}
	}

	void FTargetTracking::HandleObjectRenamed(UObject* Object, UObject* /*OldOuter*/, FName /*OldName*/)
	{
		AActor* const RenamedActor = Cast<AActor>(Object);
		UPrimitiveComponent* const RenamedComponent = Cast<UPrimitiveComponent>(Object);

		// Undo puts the locator back with the rest of the transaction.
		if ((!RenamedActor && !RenamedComponent)
			|| IsAnnotationActor(RenamedActor)
			|| GIsTransacting
			|| !IsInGameThread()
			|| !IsInEditorWorld(Object))
		{
			return;
		}

		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(GetEditorWorld(), All);
		for (UUnrealCanvasSpatialAnnotationComponent* Annotation : All)
		{
			// Resolving again would look for the old path, so this compares the target as last resolved.
			UObject* const LastTarget = Annotation->GetLastResolvedTarget();
	
			UPrimitiveComponent* const LastComponent = Cast<UPrimitiveComponent>(LastTarget);
			AActor* const LastActor = LastComponent ? LastComponent->GetOwner() : Cast<AActor>(LastTarget);

			const bool bAffected = RenamedComponent ? LastComponent == RenamedComponent : (LastActor && LastActor == RenamedActor);
			if (!bAffected)
			{
				continue;
			}

			const bool bPersist = !IsAnnotationTransient(Annotation);
			Annotation->Modify(/*bAlwaysMarkDirty*/bPersist);
			Annotation->SetTarget(LastActor, LastComponent ? LastComponent->GetName() : FString());

			if (bPersist && Annotation->GetOwner())
			{
				Annotation->GetOwner()->MarkPackageDirty();
			}
		}
	}

	TArray<uint32> FTargetTracking::StampTargets()
	{
		// Every target, not just the selection: a script can duplicate or copy actors that are not selected.
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(GetEditorWorld(), All);

		TMap<AActor*, FStampedTarget> ByTarget;
		for (UUnrealCanvasSpatialAnnotationComponent* Annotation : All)
		{
			AActor* Target = Annotation && Annotation->HasTarget() ? Annotation->GetResolvedTargetActor() : nullptr;

			// A stamp already there belongs to an operation in progress, such as Move To Level.
			if (!Target || !IsInEditorWorld(Target) || IsAnnotationActor(Target) || Target->CopyPasteId != INDEX_NONE)
			{
				continue;
			}
	
			ByTarget.FindOrAdd(Target).Snapshots.Add(MakeSnapshot(Annotation));
			// Puts back the target's own custom depth before the copy, so the copy gets that and not the mark. The gather
			// tick marks the target again.
			Annotation->RestoreTargetMarking();
		}

		TArray<uint32> Ids;
		for (TPair<AActor*, FStampedTarget>& Pair : ByTarget)
		{
			if (!IsOurCopyPasteId(NextCopyPasteId))
			{
				NextCopyPasteId = FirstCopyPasteId;
			}

			const uint32 Id = NextCopyPasteId++;
			Pair.Key->CopyPasteId = Id;
			StampedSources.Add(Pair.Key);
			Pair.Value.ClassPath = Pair.Key->GetClass()->GetClassPathName();
			StampedTargets.Add(Id, MoveTemp(Pair.Value));
			Ids.Add(Id);
		}
		return Ids;
	}

	void FTargetTracking::ResetStampedSources()
	{
		for (const TWeakObjectPtr<AActor>& Weak : StampedSources)
		{
			// A cut source is already pending kill, and undo brings the same object back.
			if (AActor* Actor = Weak.Get(/*bEvenIfGarbage*/ true); Actor && IsOurCopyPasteId(Actor->CopyPasteId))
			{
				Actor->CopyPasteId = INDEX_NONE;
			}
		}
		StampedSources.Reset();
	}

	void FTargetTracking::FinishCopies()
	{
		TArray<TPair<AActor*, const TArray<FSnapshot>*>> Work;
		for (const TWeakObjectPtr<AActor>& Weak : AddedActors)
		{
			AActor* Actor = Weak.Get();
			if (!Actor || !IsOurCopyPasteId(Actor->CopyPasteId))
			{
				continue;
			}
			// Text copied from another editor can carry an id this one also stamped, on an actor of another class.
			const FStampedTarget* Found = StampedTargets.Find(Actor->CopyPasteId);
			if (Found && Found->ClassPath == Actor->GetClass()->GetClassPathName())
			{
				Work.Emplace(Actor, &Found->Snapshots);
			}
			Actor->CopyPasteId = INDEX_NONE;
		}
		AddedActors.Reset();

		if (!Work.IsEmpty())
		{
			// Joins the paste or duplicate transaction when one is still open; otherwise this is an undo step of its own.
			const FScopedTransaction Transaction(LOCTEXT("CopyAnnotationsTx", "Copy Unreal Canvas Annotations"));
			for (const TPair<AActor*, const TArray<FSnapshot>*>& Item : Work)
			{
				RecreateAnnotations(Item.Key, *Item.Value);
			}
		}

		ResetStampedSources();
		for (const uint32 Id : DuplicateIds)
		{
			StampedTargets.Remove(Id);
		}
		DuplicateIds.Reset();
	}

	void FTargetTracking::FollowConvertedSpawnable(AActor& Target, TConstArrayView<UUnrealCanvasSpatialAnnotationComponent*> Annotations)
	{
		/** A spawnable binding whose template is a copy of the target. */
		struct FConvertedBinding
		{
			TSharedPtr<ISequencer> Sequencer;
			UMovieSceneSequence* Sequence = nullptr;
			FGuid BindingID;
			int32 BindingIndex = 0;
			UObject* Template = nullptr;
		};
		// Convert to Spawnable copies the target into a template before it destroys the target. The copy keeps its class and label.
		const auto IsCopyOfTarget = [&Target](const UObject* Template)
		{
			const AActor* TemplateActor = Cast<AActor>(Template);
			return TemplateActor && TemplateActor->GetClass() == Target.GetClass() && TemplateActor->GetActorLabel() == Target.GetActorLabel();
		};

		TArray<FConvertedBinding> Converted;
		for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			UMovieSceneSequence* Sequence = Sequencer ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
			UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			if (!Sequence || !MovieScene)
			{
				continue;
			}
			// In the level editor, Convert to Spawnable replaces the target's binding with a custom spawnable binding.
			if (const FMovieSceneBindingReferences* References = Sequence->GetBindingReferences())
			{
				for (const FMovieSceneBindingReference& Reference : References->GetAllReferences())
				{
					UMovieSceneSpawnableBindingBase* Spawnable = Cast<UMovieSceneSpawnableBindingBase>(Reference.CustomBinding.Get());
					UObject* Template = Spawnable ? Spawnable->GetObjectTemplate() : nullptr;
					if (IsCopyOfTarget(Template))
					{
						const int32 BindingIndex = References->GetReferences(Reference.ID).IndexOfByPredicate(
							[&Reference](const FMovieSceneBindingReference& Other) { return &Other == &Reference; });
						Converted.Add({ Sequencer, Sequence, Reference.ID, FMath::Max(0, BindingIndex), Template });
					}
				}
			}
			// Other Sequencers add an old-style spawnable instead.
			for (int32 Index = 0; Index < MovieScene->GetSpawnableCount(); ++Index)
			{
				FMovieSceneSpawnable& Spawnable = MovieScene->GetSpawnable(Index);
				if (IsCopyOfTarget(Spawnable.GetObjectTemplate()))
				{
					Converted.Add({ Sequencer, Sequence, Spawnable.GetGuid(), 0, Spawnable.GetObjectTemplate() });
				}
			}
		}
		// Two copies with the same class and label leave it unclear which one replaced the target.
		if (Converted.Num() != 1)
		{
			return;
		}
		const FConvertedBinding& Binding = Converted[0];

		// The template, and any actor spawned from it so far, copied the target while it was marked.
		RestoreUnmarkedCustomDepth(Target, *Binding.Template);
		for (const TWeakObjectPtr<>& Spawned : Binding.Sequencer->FindBoundObjects(Binding.BindingID, Binding.Sequencer->GetFocusedTemplateID()))
		{
			if (UObject* Copy = Spawned.Get())
			{
				RestoreUnmarkedCustomDepth(Target, *Copy);
			}
		}

		for (UUnrealCanvasSpatialAnnotationComponent* Annotation : Annotations)
		{
			const FString ComponentName = Annotation->GetResolvedTargetComponentName();
			EditAnnotation(Annotation, LOCTEXT("FollowSpawnableTx", "Move Unreal Canvas Annotations To Spawnable"),
				[&Binding, &ComponentName](UUnrealCanvasSpatialAnnotationComponent& Edited)
				{
					Edited.SetSpawnableTarget(*Binding.Sequence, Binding.BindingID, Binding.BindingIndex, ComponentName);
				});
		}
	}

	void FTargetTracking::FollowConvertedPossessable(AActor& Spawn, TConstArrayView<UUnrealCanvasSpatialAnnotationComponent*> Annotations)
	{
		const TOptional<FMovieSceneSpawnableAnnotation> Spawned = FMovieSceneSpawnableAnnotation::Find(&Spawn);
		UMovieSceneSequence* Sequence = Spawned.IsSet() ? Spawned->OriginatingSequence.Get() : nullptr;
		const FMovieSceneBindingReferences* References = Sequence ? Sequence->GetBindingReferences() : nullptr;
		if (!References)
		{
			return;
		}
		// Convert to Possessable spawns a level actor from the spawnable, binds it as a possessable, and then destroys the spawn.
		// The level actor gets the class and label of the spawn.
		const auto IsCopyOfSpawn = [&Spawn](UObject* Object)
		{
			AActor* Actor = Cast<AActor>(Object);
			return Actor && Actor != &Spawn && Actor->GetClass() == Spawn.GetClass() && Actor->GetActorLabel() == Spawn.GetActorLabel()
				&& !FMovieSceneSpawnableAnnotation::Find(Actor).IsSet();
		};

		TArray<AActor*> Possessed;
		for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (!Sequencer || Sequencer->GetFocusedMovieSceneSequence() != Sequence)
			{
				continue;
			}
			for (const FMovieSceneBindingReference& Reference : References->GetAllReferences())
			{
				if (Reference.CustomBinding)
				{
					continue;
				}
				for (const TWeakObjectPtr<>& Bound : Sequencer->FindBoundObjects(Reference.ID, Sequencer->GetFocusedTemplateID()))
				{
					if (IsCopyOfSpawn(Bound.Get()))
					{
						Possessed.AddUnique(CastChecked<AActor>(Bound.Get()));
					}
				}
			}
		}
		// Two bound actors with the same class and label leave it unclear which one replaced the spawn.
		if (Possessed.Num() != 1)
		{
			return;
		}
		AActor* Target = Possessed[0];

		// A spawnable without a template makes the level actor from the spawn, which is marked.
		RestoreUnmarkedCustomDepth(Spawn, *Target);

		for (UUnrealCanvasSpatialAnnotationComponent* Annotation : Annotations)
		{
			const FString ComponentName = Annotation->GetResolvedTargetComponentName();
			EditAnnotation(Annotation, LOCTEXT("FollowPossessableTx", "Move Unreal Canvas Annotations To Possessable"),
				[Target, &ComponentName](UUnrealCanvasSpatialAnnotationComponent& Edited)
				{
					Edited.SetTarget(Target, ComponentName);
				});
		}
	}

	void FTargetTracking::RestoreUnmarkedCustomDepth(const AActor& Target, UObject& Copy)
	{
		TInlineComponentArray<UPrimitiveComponent*> Primitives(&Target);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			// A copy keeps the names of the components it copies. A template is never registered, so it is searched by name.
			UPrimitiveComponent* Copied = Primitive ? FindObjectFast<UPrimitiveComponent>(&Copy, Primitive->GetFName()) : nullptr;
			if (!Primitive || !Copied)
			{
				continue;
			}
			bool bRenderCustomDepth = false;
			int32 StencilValue = 0;
			UUnrealCanvasSpatialAnnotationRegistry::GetUnmarkedCustomDepth(*Primitive, bRenderCustomDepth, StencilValue);
			Copied->Modify(/*bAlwaysMarkDirty*/ false);
			Copied->SetRenderCustomDepth(bRenderCustomDepth);
			Copied->SetCustomDepthStencilValue(StencilValue);
		}
	}
}

#undef LOCTEXT_NAMESPACE
