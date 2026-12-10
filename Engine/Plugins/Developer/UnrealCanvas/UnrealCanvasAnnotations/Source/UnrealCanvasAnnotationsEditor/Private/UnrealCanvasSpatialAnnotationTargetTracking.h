// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"

class AActor;
class ULevel;
class UObject;
class UUnrealCanvasSpatialAnnotationComponent;

namespace UnrealCanvasSpatialAnnotation
{
	/**
	 * Tracker that keeps annotations with their targets when the editor duplicates, copies and pastes, renames, deletes, or moves actors to another level.
	 * A copy of a target gets a copy of its annotations. Deleting or cutting a target removes its annotations in the same undo step.
	 * When Sequencer converts a target to a spawnable, or a spawnable back to a possessable, its annotations follow the new actor.
	 */
	class FTargetTracking
	{
	public:
		/** Starts following the editor's copy, cut, paste, duplicate, delete, rename and Move To Level events. */
		void Register();

		/** Stops following editor events and clears the copy-paste ids still stamped on actors. */
		void Unregister();

		/**
		 * Finishes what an editor event left open:
		 * copies annotations to actors pasted without a Begin and End event, clears copy-paste ids, and drops moves that never completed.
		 * Call from the gather tick, which never runs between a Begin and an End event.
		 */
		void Tick();

	private:
		/** Data that an annotation needs to be recreated on a copy of its target. */
		struct FSnapshot
		{
			/** Name of the marked component of the target, or empty when the annotation marks the whole actor. */
			FString ComponentName;
			FString Prompt;
			EUnrealCanvasAnnotationGroup Group = EUnrealCanvasAnnotationGroup::Group1;
			float FillOpacity = 0.6f;
			EUnrealCanvasAnnotationDepthMode DepthMode = EUnrealCanvasAnnotationDepthMode::DepthTested;
			bool bShowLabel = true;

			/** True when the annotation is saved with the level. */
			bool bPersisted = true;
		};

		/** Snapshots of one stamped target, with the class a copy of it has. */
		struct FStampedTarget
		{
			/** Path of the target's class. A pasted actor of another class is not a copy of this target. */
			FTopLevelAssetPath ClassPath;
			TArray<FSnapshot> Snapshots;
		};

		/** A target on its way to another level, with what its annotations need there. */
		struct FPendingMove
		{
			/** Name of the target before the move, for the warning when the move does not complete. */
			FName SourceName;

			/** Copy-paste id that Move To Level stamped on the target. It pastes the moved actor with the same id. */
			uint32 EngineCopyPasteId = 0;

			TWeakObjectPtr<const ULevel> DestinationLevel;
			TArray<FSnapshot> Snapshots;

			/** Annotations of the source, removed once the moved actor has its own. */
			TArray<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>> OldAnnotations;
		};

		/** Returns the data needed to recreate Annotation on a copy of its target. */
		static FSnapshot MakeSnapshot(UUnrealCanvasSpatialAnnotationComponent* Annotation);

		/** Returns snapshots of the annotations that mark Target. */
		static TArray<FSnapshot> TakeSnapshots(const AActor* Target);

		/** Spawns an annotation on NewTarget for each snapshot whose component it does not already mark. */
		static void RecreateAnnotations(AActor* NewTarget, TConstArrayView<FSnapshot> Snapshots);

		/** Replaces the stamped targets with every target in the editor world, for the clipboard. */
		void HandleCopyBegin();

		/** Stamps every target for the clipboard, and starts a delete. */
		void HandleCutBegin();

		/** Clears the stamps on the sources, and ends the delete. */
		void HandleCutEnd();

		/** Stamps every target for the duplicate. */
		void HandleDuplicateBegin();

		/** Starts a delete. Targets deleted until its end lose their annotations. */
		void HandleDeleteBegin();

		/** Ends a delete. */
		void HandleDeleteEnd();

		/** Collects an added scene actor, which can be a copy of a stamped target. */
		void HandleActorAdded(AActor* Actor);

		/**
		 * Removes the annotations of a target deleted during a delete or cut. Moves those of a target converted to a spawnable,
		 * and those of a spawn whose binding was converted to a possessable.
		 */
		void HandleActorDeleted(AActor* Actor);

		/** Records each moving target, so its annotations follow it to DestLevel. */
		void HandleMoveActorsToLevel(const TArray<AActor*>& ActorsToMove, const ULevel* DestLevel);

		/** Gives each actor that Move To Level pasted the annotations of its source. */
		void HandlePasteActorsEnd(const TArray<AActor*>& PastedActors);

		/** Points the annotations of a renamed target at its new name. */
		void HandleObjectRenamed(UObject* Object, UObject* OldOuter, FName OldName);

		/** Stamps each target in the editor world with a copy-paste id, adds its snapshots to StampedTargets, and returns the ids. */
		TArray<uint32> StampTargets();

		/** Clears the copy-paste ids this class stamped on source actors. */
		void ResetStampedSources();

		/**
		 * Recreates annotations on each collected actor that is a copy of a stamped target, in one undo step. Then clears
		 * the stamps on the sources and drops the stamped targets of a finished duplicate.
		 */
		void FinishCopies();

		/**
		 * Moves Annotations to the spawnable that an open Sequencer just made from Target with Convert to Spawnable, if there is one.
		 * Also puts back Target's own custom depth on the spawnable's template and on its spawns, which copied Target while it was marked.
		 * Call while Target is still alive.
		 */
		static void FollowConvertedSpawnable(AActor& Target, TConstArrayView<UUnrealCanvasSpatialAnnotationComponent*> Annotations);

		/**
		 * Moves Annotations to the level actor that an open Sequencer just made from Spawn with Convert to Possessable, if there is one.
		 * Also puts back the spawn's own custom depth on that actor, which may have copied the spawn while it was marked.
		 * Call while Spawn is still alive.
		 */
		static void FollowConvertedPossessable(AActor& Spawn, TConstArrayView<UUnrealCanvasSpatialAnnotationComponent*> Annotations);

		/** Sets each primitive of Copy back to the custom depth settings that the primitive of Target with the same name had before it was marked. */
		static void RestoreUnmarkedCustomDepth(const AActor& Target, UObject& Copy);

		/** Stamped targets by copy-paste id. The clipboard's entries stay until the next copy, so a paste can repeat. */
		TMap<uint32, FStampedTarget> StampedTargets;

		/** Ids stamped for the duplicate in progress. A duplicate never reaches the clipboard, so they go when it ends. */
		TArray<uint32> DuplicateIds;

		/** Source actors that carry a copy-paste id from this class. */
		TArray<TWeakObjectPtr<AActor>> StampedSources;

		/** Scene actors added since the last FinishCopies. Only copies of stamped targets are acted on. */
		TArray<TWeakObjectPtr<AActor>> AddedActors;

		/** Targets moving to another level, until the moved actor is pasted there. */
		TArray<FPendingMove> PendingMoves;

		/** Next id to stamp, within the range this class reserves. */
		uint32 NextCopyPasteId = 0;

		/** Number of delete and cut events that have begun and not yet ended. */
		int32 DeleteDepth = 0;
	};
}
