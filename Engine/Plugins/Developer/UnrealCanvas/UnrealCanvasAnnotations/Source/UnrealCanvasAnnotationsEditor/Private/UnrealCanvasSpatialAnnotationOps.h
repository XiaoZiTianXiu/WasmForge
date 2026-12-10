// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasProxyTypes.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"
#include "JsonDomBuilder.h"
#include "Stats/Stats.h"
#include "Templates/Function.h"

DECLARE_STATS_GROUP(TEXT("UnrealCanvasAnnotations"), STATGROUP_UnrealCanvasAnnotations, STATCAT_Advanced);
DECLARE_CYCLE_STAT_EXTERN(TEXT("TickGather Total"), STAT_UnrealCanvasAnnotationTickGather, STATGROUP_UnrealCanvasAnnotations, );
DECLARE_CYCLE_STAT_EXTERN(TEXT("Annotation Gather"), STAT_UnrealCanvasAnnotationGather, STATGROUP_UnrealCanvasAnnotations, );
DECLARE_DWORD_COUNTER_STAT_EXTERN(TEXT("Annotations Found"), STAT_UnrealCanvasAnnotationsFound, STATGROUP_UnrealCanvasAnnotations, );

class UWorld;
class FSceneView;
// GLOBAL forward declarations for engine types referenced via `class X*` parameters INSIDE
// namespace UnrealCanvasSpatialAnnotation below (AActor). Without them, the
// elaborated-type-specifier in a parameter declares a namespace-LOCAL phantom type instead of the
// engine's global one — order-dependent, so a unity build masks it (a blob neighbour declares the
// global first) while a non-unity / farm build binds to the phantom and fails.
class AActor;
class AUnrealCanvasSpatialAnnotationActor;
class UPrimitiveComponent;
class UStaticMesh;
class UUnrealCanvasSpatialAnnotationComponent;
struct FUnrealCanvasStencilColorEntry;

namespace UnrealCanvasSpatialAnnotation
{
	struct FGroupState
	{
		EUnrealCanvasAnnotationGroup ActiveGroup = EUnrealCanvasAnnotationGroup::Group1;
		bool Visible[UnrealCanvasAnnotationGroups::Count] = { true, true, true, true, true, true, true, true };
	};
	FGroupState& GroupState();

	// Solo one colour group (1-8) and make it active; a number outside 1-8 hides every group.
	void IsolateAnnotationGroup(int32 GroupNumber);

	// True restores every group; FALSE HIDES THEM ALL, blanking the overlay and the matte.
	void SetAllAnnotationGroupsVisible(bool bVisible);

	// Show only the listed groups (1-8); ids outside it match nothing. A hidden active group moves to
	// the lowest visible one, or stays put when the call leaves nothing visible.
	void SetVisibleAnnotationGroups(const TArray<int32>& GroupNumbers);

	UWorld* GetEditorWorld();

	void CollectAnnotations(UWorld* World, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out);

	UUnrealCanvasSpatialAnnotationComponent* FindAnnotationById(UWorld* World, const FGuid& Id);

	int32 AllocateObjectId(UWorld* World);

	void EnsureObjectIdsAssigned(UWorld* World);
	void EnsureObjectIdsAssigned(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All);

	/** Indicates whether Actor is the actor of a placed proxy or of an annotation that marks a scene actor. */
	bool IsAnnotationActor(const class AActor* Actor);

	/** Indicates whether C is a placed proxy region rather than an annotation that marks a scene actor. */
	bool IsProxyAnnotation(const UUnrealCanvasSpatialAnnotationComponent* C);

	/** Indicates whether Actor is in a level instance that is not being edited, whose level is read-only. */
	bool IsInReadOnlyLevelInstance(const class AActor* Actor);

	/** Indicates whether AnnotateExistingActor accepts Actor: a scene actor with a primitive component, outside a read-only level instance. */
	bool CanAnnotateActor(const class AActor* Actor);

	/** Returns the annotation that marks exactly this actor, or null. */
	UUnrealCanvasSpatialAnnotationComponent* FindAnnotationForTarget(UWorld* World, class AActor* Actor);

	/** Appends the annotations that mark Actor or one of its components. */
	void FindAnnotationsTargeting(UWorld* World, const class AActor* Actor, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out);

	/** Returns the world bounds of what the annotation marks: its proxy shape, or its resolved target. Invalid when unresolved. */
	FBox GetAnnotationBounds(UUnrealCanvasSpatialAnnotationComponent* C);

	/**
	 * Spawns the hidden actor of an annotation that marks Target, or its component named ComponentName, in Target's
	 * level. Sets only the target and a free ObjectId. Callers own the transaction.
	 */
	UUnrealCanvasSpatialAnnotationComponent* SpawnTargetAnnotation(class AActor* Target, const FString& ComponentName, bool bPersist);

	/**
	 * Annotates a scene actor. The annotation is its own hidden actor in the target's level, so the target is never
	 * changed on disk. Annotating the same target again reuses its annotation.
	 * Returns null for an actor that CanAnnotateActor refuses.
	 */
	UUnrealCanvasSpatialAnnotationComponent* AnnotateExistingActor(class AActor* Target, const FString& Prompt, bool bShowLabel = true);

	/**
	 * Adds the scene actors to the active group in one undo step. An actor with no annotation gets one with no prompt.
	 * An annotated actor keeps its prompt. Annotation actors are skipped. Returns how many were tagged.
	 */
	int32 TagActors(TConstArrayView<AActor*> Actors);

	/** Runs TagActors on the selected actors. */
	int32 TagSelectedActors();

	/**
	 * Hides the level editor's transform gizmo while the only selected actors with a scene component are actors of
	 * annotations that mark a scene actor. The level editor shows it again on the next selection change.
	 */
	void HideGizmoForTargetAnnotations();

	AUnrealCanvasSpatialAnnotationActor* PlaceProxy(
		UWorld* World,
		const FVector& Location,
		const FRotator& Rotation,
		const FString& Prompt,
		const FLinearColor& Color,
		double ScaleCm,
		bool bSelect,
		EUnrealCanvasAnnotationShape Shape = EUnrealCanvasAnnotationShape::Cube);

	FVector DefaultSpawnLocation();

	// PlaceProxy plus the group and full scale, in one undo step. An unset Group uses the active one.
	UUnrealCanvasSpatialAnnotationComponent* PlaceAnnotation(
		UWorld* World,
		const FTransform& Transform,
		const FString& Prompt,
		TOptional<EUnrealCanvasAnnotationGroup> Group,
		EUnrealCanvasAnnotationShape Shape);

	// Recolours the annotation and its proxy and re-derives the stencil. Callers own Modify and the transaction.
	void ApplyGroup(UUnrealCanvasSpatialAnnotationComponent* C, EUnrealCanvasAnnotationGroup Group);

	// Changes whichever of prompt and group is set, in one undo step. Only a persisted annotation dirties the level.
	void UpdateAnnotation(UUnrealCanvasSpatialAnnotationComponent* C, const TOptional<FString>& Prompt, TOptional<EUnrealCanvasAnnotationGroup> Group);

	// Swaps a placed proxy's mesh, in one undo step. False when C marks a scene actor, which has no shape of its own.
	bool SetAnnotationShape(UUnrealCanvasSpatialAnnotationComponent* C, EUnrealCanvasAnnotationShape Shape);

	// Sets a placed proxy's mesh, in one undo step. False when C marks a scene actor or Mesh is null.
	bool SetAnnotationMesh(UUnrealCanvasSpatialAnnotationComponent* C, UStaticMesh* Mesh);

	// Moves a placed proxy, in one undo step. False when C marks a scene actor.
	bool SetAnnotationTransform(UUnrealCanvasSpatialAnnotationComponent* C, const FTransform& Transform);

	// Points an annotation at another target, in one undo step. Callers check the target is valid.
	void SetAnnotationTarget(UUnrealCanvasSpatialAnnotationComponent* C, class AActor* Actor);

	// Runs Edit on the annotation in one undo step. Only a persisted annotation dirties the level.
	void EditAnnotation(UUnrealCanvasSpatialAnnotationComponent* C, const FText& TransactionLabel, TFunctionRef<void(UUnrealCanvasSpatialAnnotationComponent&)> Edit);

	void AssignStencilId(UUnrealCanvasSpatialAnnotationComponent* C);

	// The inverse: takes the owner's primitives back off CustomDepth.
	void ClearStencilId(class AActor* Owner);

	// Re-derives every annotation's stencil id from its group. Idempotent, so TickGather can call it.
	void EnsureStencilIdsAssigned(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All);

	// Removes one annotation with its actor. NOT transacted - callers own that.
	bool RemoveAnnotation(UUnrealCanvasSpatialAnnotationComponent* C);

	int32 DestroyAllAnnotations(UWorld* World);

	// Removes the annotations of these annotation actors and the annotations that mark these scene actors,
	// skipping actors outside World. Scene actors are never destroyed.
	int32 RemoveAnnotationsFromActors(UWorld* World, TConstArrayView<AActor*> Actors);

	// Runs RemoveAnnotationsFromActors on the selected actors. The inverse of TagSelectedActors.
	int32 RemoveAnnotationsFromSelectedActors(UWorld* World);

	// Collects the annotations of the selected actors, in selection order. A selected annotation actor gives its own
	// annotation, and a selected scene actor gives the annotations that mark it.
	void CollectSelectedAnnotations(UWorld* World, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out);

	// Replaces the editor selection with the annotations' own actors, in one undo step.
	void SelectAnnotations(TConstArrayView<UUnrealCanvasSpatialAnnotationComponent*> Annotations);

	// Moves the selected annotations (see CollectSelectedAnnotations) into Group, in one undo step.
	// Returns how many changed group.
	int32 MoveSelectedAnnotationsToGroup(EUnrealCanvasAnnotationGroup Group);

	// Turns the annotation components in All that are saved on scene actors into annotation actors that reference them.
	// Not undoable, so undo cannot bring back the old form. Returns how many were converted.
	// Collect again after a conversion: All is then stale.
	int32 ConvertLegacyAnnotations(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All);

	int32 PersistAnnotations(UWorld* World);

	// Whether annotations created from now on are saved with the level (the user setting).
	bool ShouldPersistNewAnnotations();

	// True for an annotation that was created as scratch work, so nothing about it may reach the level.
	bool IsAnnotationTransient(const UUnrealCanvasSpatialAnnotationComponent* C);

	// Recomputed by the gather tick from the list it already holds. The Spatial Annotation mode reads the cached
	// count on every paint, so it never sweeps the world.
	void RefreshTransientAnnotationCount(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All);
	int32 TransientAnnotationCount();

	// Takes the annotation stencil off every target in World so a level save cannot record it on them,
	// then puts it back. Paired: call Restore for each Scrub.
	void ScrubAnnotationsForSave(UWorld* World);
	void RestoreAnnotationsAfterSave();

	// Undoes a scrub whose save bailed before its Restore. Call from the gather tick, never mid-save.
	void ReconcileAbandonedSaveScrub();

	void CollectProxyInstances(UWorld* World, TArray<FUnrealCanvasProxyInstance>& Out, bool bShowInViewport = false);
	void CollectProxyInstances(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All, TArray<FUnrealCanvasProxyInstance>& Out, bool bShowInViewport = false);

	void BuildAnnotationStencilColorMap(UWorld* World, TArray<FUnrealCanvasStencilColorEntry>& Out);
	void BuildAnnotationStencilColorMap(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All, TArray<FUnrealCanvasStencilColorEntry>& Out);

	// Pixels are relative to the rendered frame (View->UnscaledViewRect), not the viewport.
	bool ProjectBoxToScreen(const FSceneView* View, const FBox& WorldBox, FBox2D& OutPixelRect);

	FString GatherVisibleAnnotationsJson(UWorld* World);
	FString GatherVisibleAnnotationsJson(UWorld* World, const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All);

	// Emits the core per-annotation JSON fields (id, objectId, prompt, color{r,g,b,a},
	// colorName, group). Callers append any extra fields afterwards.
	void WriteAnnotationCoreJson(const UUnrealCanvasSpatialAnnotationComponent* C, FJsonDomBuilder::FObject& OutObj);
}
